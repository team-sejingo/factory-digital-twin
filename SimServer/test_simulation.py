"""Reference timings, resource exclusion, playback coverage and API validation."""
from copy import deepcopy
import pytest
from fastapi.testclient import TestClient
from api import app
from replay import DEFAULT, build

def test_reference_and_p2_improvement():
    data=build(DEFAULT)
    assert [r['completed'] for r in data['results']]==[6,12,18,22]
    assert [r['meanWaitTotalSec']['P2'] for r in data['results']]==[0,75,225,702]
    single=data['results'][0]['timeline']
    def at(t): return next(s for s in single if s['startSec']<=t<s['endSec'])
    assert at(40)['type']=='MOVE'
    assert (at(58)['type'],at(58)['stationId'])==('WORK','P1')
    assert at(49)['startSec']==40 and at(49)['endSec']==58
    assert [s['endSec'] for s in single if s.get('stationId')=='INSP' and s['type']=='WORK' and s['endSec']<=3600]==[530,1078,1626,2174,2722,3270]
    req=deepcopy(DEFAULT); req['stationTimes']['P2']=110
    four=build(req)['results'][-1]
    assert four['completed']==24 and four['meanWaitTotalSec']['P2']==270

@pytest.mark.parametrize('model',['fifo-v1','block-v1'])
@pytest.mark.parametrize('duration',[1,530,3600,14400])
def test_resource_exclusion_and_complete_timeline(model,duration):
    req=dict(DEFAULT,model=model,durationSec=duration)
    for result in build(req)['results']:
        for agv in range(1,result['agvCount']+1):
            segs=sorted((s for s in result['timeline'] if s['agvId']==agv),key=lambda s:s['startSec'])
            assert segs[0]['startSec']==0
            assert segs[-1]['endSec']>=duration
            assert all(a['endSec']==b['startSec'] for a,b in zip(segs,segs[1:]))
        for station in DEFAULT['stationTimes']:
            work=sorted((s for s in result['timeline'] if s['type']=='WORK' and s['stationId']==station),key=lambda s:s['startSec'])
            assert all(a['endSec']<=b['startSec'] for a,b in zip(work,work[1:]))

def test_api_and_invalid_inputs():
    client=TestClient(app)
    assert client.get('/health').json()=={'ok':True}
    assert client.post('/simulation/run',json=DEFAULT).json()==build(DEFAULT)
    for change in [dict(agvCounts=[True]),dict(agvCounts=[1,1]),dict(agvCounts=[0]),dict(durationSec=0),dict(travelTimeSec=0),dict(repeatCount=30),dict(model='unknown'),dict(stationTimes=dict(DEFAULT['stationTimes'],P2=-1)),dict(stationTimes={'P2':140})]:
        assert client.post('/simulation/run',json=dict(DEFAULT,**change)).status_code==422
