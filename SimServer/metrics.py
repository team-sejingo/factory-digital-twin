"""구간 목록 → 지표. 모든 시간은 관측 종료 H(기본 3,600초)에서 잘라서 센다."""
from model import ROUTE


def observed(start, end, H):
    """[start, end) 중 [0, H] 안에 들어온 길이. 3,580~3,720초 작업이면 20초."""
    return max(0.0, min(end, H) - start)


def summarize(log, H=3600):
    work = {s: 0.0 for s in ROUTE}
    wait = {s: 0.0 for s in ROUTE}
    block = {s: 0.0 for s in ROUTE}
    starts = {s: 0 for s in ROUTE}
    completed = 0
    load_starts = {}                               # agvId → LOAD 작업 시작 시각들

    for agv, kind, s, e, where in log:
        if kind == 'WORK':
            work[where] += observed(s, e, H)
            starts[where] += 1
            if where == 'INSP' and 0 < e <= H:     # 검사 '종료'만 생산 1대로 센다
                completed += 1
            if where == 'LOAD':
                load_starts.setdefault(agv, []).append(s)
        elif kind == 'WAIT':
            wait[where] += observed(s, e, H)
        elif kind == 'BLOCK':
            block[where] += observed(s, e, H)

    # 한 바퀴 = 같은 AGV의 LOAD 작업 시작 → 다음 LOAD 작업 시작 (끝난 바퀴만)
    laps = [b - a for ts in load_starts.values() for a, b in zip(ts, ts[1:]) if b <= H]

    return {
        'completed': completed,
        'meanThroughput': round(completed * 3600 / H, 2),
        'meanUtilization': {s: round(work[s] / H, 4) for s in ROUTE},
        'meanWaitTotalSec': {s: round(wait[s], 1) for s in ROUTE},
        'meanBlockTotalSec': {s: round(block[s], 1) for s in ROUTE},
        'meanWaitPerVisitSec': {s: (round(wait[s] / starts[s], 1) if starts[s] else None) for s in ROUTE},
        'meanLapSec': round(sum(laps) / len(laps), 1) if laps else None,
    }


def to_timeline(log):
    """튜플 → JSON 구간. MOVE는 from/to, 나머지는 stationId."""
    out = []
    for agv, kind, s, e, where in log:
        seg = {'agvId': agv, 'type': kind, 'startSec': s, 'endSec': e}
        if kind == 'MOVE':
            seg['from'], seg['to'] = where
        else:
            seg['stationId'] = where
        out.append(seg)
    return out
