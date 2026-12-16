from copy import deepcopy
import pytest
from replay import DEFAULT,build
from traffic import run,STOPS,LOOP_CM,GAP_CM
import math

@pytest.mark.parametrize('n',[1,2,3,4])
def test_no_teleport_or_overlap(n):
    rows=run(n,DEFAULT['stationTimes'],horizon=1200)
    by_id={i:sorted([s for s in rows if s['agvId']==i],key=lambda s:s['startSec']) for i in range(1,n+1)}
    for segs in by_id.values():
        for a,b in zip(segs,segs[1:]):
            assert a['endSec']==b['startSec']
            assert a['endDistanceCm']==pytest.approx(b['startDistanceCm'],abs=1e-5)
        assert all(s['endDistanceCm']>=s['startDistanceCm'] for s in segs)
    # Between the union of all segment boundaries, positions are linear. Checking
    # both endpoints proves separation for the entire interpolated replay.
    boundaries=sorted({min(1200,s[k]) for s in rows for k in ('startSec','endSec')})
    cursors={i:0 for i in by_id}
    for t in boundaries:
        pos=[]
        for i,segs in by_id.items():
            while cursors[i]<len(segs)-1 and t>=segs[cursors[i]]['endSec']:cursors[i]+=1
            s=segs[cursors[i]];a=max(0,min(1,(t-s['startSec'])/(s['endSec']-s['startSec'])))
            pos.append(s['startDistanceCm']+a*(s['endDistanceCm']-s['startDistanceCm']))
        for i,p in enumerate(pos):assert pos[i-1]+(LOOP_CM if i==0 else 0)-p>=GAP_CM-1e-4
    assert all(s['endSec']>s['startSec'] for s in rows)

def test_single_vehicle_reference():
    rows=run(1,DEFAULT['stationTimes'])
    completed=[s['endSec'] for s in rows if s['type']=='WORK' and s['stationId']=='INSP' and s['endSec']<=3600]
    assert completed==[530,1078,1626,2174,2722,3270]

def test_traffic_contract_and_unfinished_work():
    req=deepcopy(DEFAULT);req.update(model='traffic-v2',durationSec=1)
    data=build(req)
    assert all(r['completed']==0 for r in data['results'])
    assert data['results'][0]['timeline'][0]['endSec']==40
    assert data['minimumGapCm']==30

def test_wait_is_behind_station_and_reentry_moves():
    rows=run(2,DEFAULT['stationTimes'],horizon=700)
    second=[s for s in rows if s['agvId']==2]
    wait=next(s for s in second if s['type']=='WAIT' and s['stationId']=='P1' and s['startSec']>100)
    assert wait['endDistanceCm']<STOPS[1]
    k=second.index(wait)
    assert second[k+1]['type']=='MOVE'
    assert second[k+1]['startDistanceCm']==wait['endDistanceCm']
    assert second[k+1]['endSec']>second[k+1]['startSec']

def test_curve_clearance_for_current_vehicle_envelope():
    from traffic import point_at
    # Sampling every 0.1cm bounds the distance error by <=0.1cm between samples.
    minimum=min(math.dist(point_at(k/10),point_at(k/10+GAP_CM)) for k in range(math.ceil(LOOP_CM*10)))
    assert minimum-0.1>math.hypot(24,22)

def test_api_accepts_continuous_model():
    from fastapi.testclient import TestClient
    from api import app
    response=TestClient(app).post('/simulation/run',json=dict(DEFAULT,model='traffic-v2',durationSec=120))
    assert response.status_code==200
    data=response.json()
    assert data['pathSpacingCm']==GAP_CM
    assert all('startDistanceCm' in s and 'endDistanceCm' in s for r in data['results'] for s in r['timeline'])
