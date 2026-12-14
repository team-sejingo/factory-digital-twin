"""조건 하나로 1~4대를 계산해 FactoryTwin_Replay.json과 같은 모양의 dict를 만든다.
API 응답과 파일 저장이 이 함수 하나를 같이 쓴다 (언리얼 파서도 하나로 충분)."""
import json
import sys

from model import run
from metrics import summarize, to_timeline

DEFAULT = {
    'schemaVersion': 1,
    'model': 'fifo-v1',
    'agvCounts': [1, 2, 3, 4],
    'durationSec': 3600,
    'repeatCount': 1,
    'stationTimes': {'LOAD': 40, 'P1': 65, 'P2': 140, 'P3': 70, 'P4': 75, 'INSP': 50},
    'travelTimeSec': 18,
}


def build(req):
    H = req['durationSec']
    results = []
    for n in req['agvCounts']:
        if req['model']=='traffic-v2':
            from traffic import run as run_traffic, as_log
            timeline=run_traffic(n,req['stationTimes'],req['travelTimeSec'],H)
            log=as_log(timeline)
        else:
            log = run(n, req['stationTimes'], req['travelTimeSec'], H, req['model'])
            timeline=to_timeline(log)
        item = {'agvCount': n, 'representativeRun': 1}
        item.update(summarize(log, H))
        item['timeline'] = timeline
        results.append(item)
    out = {k: req[k] for k in ('schemaVersion', 'model', 'durationSec', 'repeatCount',
                              'stationTimes', 'travelTimeSec')}
    if req['model']=='traffic-v2': out.update(minimumGapCm=30, pathSpacingCm=42, integrationStepSec=0.1)
    out['results'] = results
    return out


if __name__ == '__main__':
    # 사용: python replay.py [fifo-v1|block-v1] [P2초]
    req = dict(DEFAULT, model='traffic-v2')
    if len(sys.argv) > 1:
        req['model'] = sys.argv[1]
    if len(sys.argv) > 2:
        req['stationTimes'] = dict(req['stationTimes'], P2=int(sys.argv[2]))
    data = build(req)
    with open('FactoryTwin_Replay.json', 'w', encoding='utf-8') as f:
        json.dump(data, f, ensure_ascii=False, indent=1)
    for r in data['results']:
        print(r['agvCount'], '대:', r['completed'], '대 완료,',
              'P2 가동률', r['meanUtilization']['P2'],
              'P2 대기', r['meanWaitTotalSec']['P2'], '초,',
              'P1 막힘', r['meanBlockTotalSec']['P1'], '초,',
              '바퀴', r['meanLapSec'], '초')
