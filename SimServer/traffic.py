"""Continuous positions on FactoryMap's closed spline, with a 30cm centre gap.

0.1s deterministic steps; linear segments preserve positions for Unreal seeking.
Queueing happens before the occupied station, and entering it takes real travel time.
"""
import math

ROUTE = ['LOAD', 'P1', 'P2', 'P3', 'P4', 'INSP']
# A 42cm path gap gives >=33.99cm centre separation on the tightest 14cm
# corner. This clears the current 24x22cm vehicle's 32.56cm diagonal,
# while satisfying a minimum 30cm centre gap even through turns.
GAP_CM = 42.0
STEP_SEC = 0.1


def geometry():
    # Keep these layout-cm coordinates in sync with FactoryMap::BuildPath.
    points = [(50., 15.), (29., 15.)]
    stops = [0]
    def arc(cx, cy, a, b):
        for k in range(1, 7):
            angle = math.radians(a + (b-a)*k/6)
            points.append((cx+14*math.cos(angle), cy+14*math.sin(angle)))
    arc(29,29,-90,-180)
    points.append((15,38.87)); stops.append(len(points)-1)
    points.extend([(15,67.5),(15,71)]); stops.append(len(points)-2)
    arc(29,71,180,90)
    points.append((38.87,85)); stops.append(len(points)-1)
    points.extend([(67.5,85),(71,85)]); stops.append(len(points)-2)
    arc(71,71,90,0)
    points.extend([(85,43.63),(85,29)]); stops.append(len(points)-2)
    arc(71,29,0,-90)
    distances=[0.]
    for a,b in zip(points,points[1:]): distances.append(distances[-1]+math.dist(a,b))
    return [distances[i] for i in stops], distances[-1]+math.dist(points[-1],points[0]),points


STOPS, LOOP_CM, PATH = geometry()


def point_at(distance):
    remaining=distance%LOOP_CM
    for a,b in zip(PATH,PATH[1:]+PATH[:1]):
        length=math.dist(a,b)
        if remaining<=length:
            return tuple(a[k]+(b[k]-a[k])*remaining/length for k in (0,1))
        remaining-=length
    return PATH[0]


def run(n, times, travel=18, horizon=3600):
    positions=[-i*GAP_CM for i in range(n)]
    target=[0.]*n
    station=[0]*n
    work_end=[None]*n
    logs=[[] for _ in range(n)]

    def append(i, kind, t, end, start_pos, end_pos):
        j=station[i]
        row={'agvId':i+1,'type':kind,'startSec':round(t,6),'endSec':round(end,6),
             'startDistanceCm':round(start_pos,6),'endDistanceCm':round(end_pos,6)}
        if kind=='MOVE': row.update({'from':ROUTE[(j-1)%6],'to':ROUTE[j]})
        else: row['stationId']=ROUTE[j]
        # Merge intervals only when their velocities match, retaining exact stops.
        last=logs[i][-1] if logs[i] else None
        velocity=(end_pos-start_pos)/(end-t)
        if last and last['type']==kind and last.get('stationId')==row.get('stationId') and last.get('to')==row.get('to'):
            old_v=(last['endDistanceCm']-last['startDistanceCm'])/(last['endSec']-last['startSec'])
            if abs(old_v-velocity)<1e-5 and abs(last['endSec']-t)<1e-5:
                last['endSec']=row['endSec'];last['endDistanceCm']=row['endDistanceCm'];return
        logs[i].append(row)

    for tick in range(math.ceil(horizon/STEP_SEC)):
        t=round(tick*STEP_SEC,6);end=min(horizon,round((tick+1)*STEP_SEC,6));dt=end-t
        for i in range(n):
            if work_end[i] is not None and t+1e-7>=work_end[i]:
                work_end[i]=None
                old=station[i];station[i]=(old+1)%6
                target[i]+=(STOPS[station[i]]-STOPS[old])%LOOP_CM
            if work_end[i] is None and abs(positions[i]-target[i])<1e-6:
                # Capacity one: the previous vehicle may still occupy this stop.
                work_end[i]=round(t+times[ROUTE[station[i]]],6)
        wanted=[]
        for i in range(n):
            leg=(STOPS[station[i]]-STOPS[(station[i]-1)%6])%LOOP_CM
            wanted.append(positions[i] if work_end[i] is not None else min(target[i],positions[i]+leg/travel*dt))
        # Simultaneous constraint projection also handles the last->first loop seam.
        for _ in range(n):
            for i in range(n):
                ahead=wanted[i-1]+(LOOP_CM if i==0 else 0)
                wanted[i]=min(wanted[i],ahead-GAP_CM)
        for i in range(n):
            assert wanted[i]>=positions[i]-1e-6
            kind='WORK' if work_end[i] is not None else 'MOVE' if wanted[i]-positions[i]>1e-7 else 'WAIT'
            append(i,kind,t,end,positions[i],wanted[i])
        positions=wanted
    # An unfinished WORK must retain its true end so it is not counted as completed.
    for i in range(n):
        if logs[i] and logs[i][-1]['type']=='WORK' and work_end[i]>horizon:
            logs[i][-1]['endSec']=work_end[i]
    return sorted([s for vehicle in logs for s in vehicle],key=lambda s:(s['startSec'],s['agvId']))


def as_log(timeline):
    return [(s['agvId'],s['type'],s['startSec'],s['endSec'],
             (s['from'],s['to']) if s['type']=='MOVE' else s['stationId']) for s in timeline]
