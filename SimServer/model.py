"""한 회차 시뮬레이션. 결과는 구간(timeline) 목록이다.

구간 하나 = (agvId, type, startSec, endSec, where)
  type  WAIT  : 정지 지점에 들어가려고 기다림. where = 들어가려는 정지 지점
        WORK  : 정지 지점에서 작업. where = 정지 지점
        BLOCK : 작업은 끝났는데 다음 정지 지점이 차서 제자리에 서 있음 (block-v1만). where = 서 있는 정지 지점
        MOVE  : 다음 정지 지점으로 이동. where = (from, to)
"""
import simpy

ROUTE = ['LOAD', 'P1', 'P2', 'P3', 'P4', 'INSP']


def _next(j):
    return (j + 1) % len(ROUTE)


def run(n, times, travel=18, horizon=3600, model='fifo-v1'):
    env = simpy.Environment()
    log = []
    # 공정마다 자원 하나. 모든 AGV가 '같은' 자원을 나눠 쓴다 (AGV마다 만들면 안 됨)
    res = {s: simpy.Resource(env, capacity=1) for s in ROUTE}

    def agv_fifo(i):
        """fifo-v1: 작업이 끝나면 설비를 비우고 이동한다. 대기 공간은 무제한이라고 가정."""
        while True:
            for j, s in enumerate(ROUTE):
                t = env.now
                with res[s].request() as req:      # with를 벗어나면 자동으로 release
                    yield req                      # 자리가 날 때까지 멈춤
                    a = env.now
                    if a > t:
                        log.append((i, 'WAIT', t, a, s))
                    yield env.timeout(times[s])    # 작업 시간만큼 가상 시계를 넘김
                    log.append((i, 'WORK', a, env.now, s))
                b = env.now                        # ← with 밖: 설비를 비운 뒤 이동
                yield env.timeout(travel)
                log.append((i, 'MOVE', b, env.now, (s, ROUTE[_next(j)])))

    def agv_block(i):
        """block-v1: 다음 정지 지점을 얻은 뒤에야 지금 자리를 비운다 (현장 간격 286mm 반영)."""
        t = env.now
        cur = res['LOAD'].request()
        yield cur
        if env.now > t:
            log.append((i, 'WAIT', t, env.now, 'LOAD'))
        j = 0
        while True:
            s = ROUTE[j]
            a = env.now
            yield env.timeout(times[s])
            log.append((i, 'WORK', a, env.now, s))

            nxt_station = ROUTE[_next(j)]
            t = env.now
            nxt = res[nxt_station].request()       # 지금 자리(cur)를 쥔 채로 다음 자리를 요청
            yield nxt
            if env.now > t:
                log.append((i, 'BLOCK', t, env.now, s))
            res[s].release(cur)                    # 다음 자리를 얻었으니 이제 비움

            b = env.now
            yield env.timeout(travel)
            log.append((i, 'MOVE', b, env.now, (s, nxt_station)))
            cur, j = nxt, _next(j)

    body = agv_fifo if model == 'fifo-v1' else agv_block
    for i in range(1, n + 1):                      # 번호 순서대로 시작 → 동시 도착은 작은 번호가 먼저
        env.process(body(i))

    # 고정 시간 모델: 3,600초 직전에 시작한 구간까지 끝나도록 여유를 두고 돌린다
    env.run(until=horizon + n * max(times.values()) + travel + 1)
    return sorted((e for e in log if e[2] < horizon), key=lambda e: (e[2], e[0]))
