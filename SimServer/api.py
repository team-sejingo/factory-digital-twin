"""POST /simulation/run — 실행: python -m uvicorn api:app --host 127.0.0.1 --port 8000"""
from typing import Annotated, Dict, List, Literal
from math import isfinite

from fastapi import FastAPI
from pydantic import BaseModel, Field, field_validator

from model import ROUTE
from replay import build

app = FastAPI(title='FactoryTwin Simulation')


class RunRequest(BaseModel):
    schemaVersion: Literal[1] = 1
    model: Literal['fifo-v1', 'block-v1', 'traffic-v2'] = 'traffic-v2'
    agvCounts: List[Annotated[int, Field(strict=True)]] = [1, 2, 3, 4]
    durationSec: int = Field(3600, gt=0, le=4 * 3600)
    repeatCount: Literal[1] = 1                      # 고정 시간 모델은 1회만
    stationTimes: Dict[str, float]
    travelTimeSec: float = Field(18, ge=0.1, le=3600, allow_inf_nan=False)

    @field_validator('agvCounts')
    @classmethod
    def check_counts(cls, v):
        if not v or len(set(v)) != len(v) or any(n not in (1, 2, 3, 4) for n in v):
            raise ValueError('agvCounts는 1~4 정수, 중복 없이')
        return sorted(v)

    @field_validator('stationTimes')
    @classmethod
    def check_times(cls, v):
        if set(v) != set(ROUTE):
            raise ValueError(f'stationTimes 키는 정확히 {ROUTE}')
        if any(not isfinite(t) or t < 0.1 or t > 3600 for t in v.values()):
            raise ValueError('작업 시간은 유한한 0.1~3600초이어야 함')
        return v


@app.post('/simulation/run')
def simulation_run(req: RunRequest):
    # 검증에 실패하면 FastAPI가 알아서 422와 이유를 돌려준다
    return build(req.model_dump())


@app.get('/health')
def health():
    return {'ok': True}
