# -*- coding: utf-8 -*-
"""
웹캠 중계 v0 — 마커 없이 천장 웹캠 화면에서 맵(흰 매트)과 AGV(검은 덩어리)를 찾아
AGV 위치를 언리얼에 UDP로 보낸다.

  cam  10Hz  {"t":"cam","seq":1204,"x":412.5,"y":233.0,"yaw":87.2,"ok":1}
  hb    1Hz  {"t":"hb","cam":1,"mqtt":0}

어떻게 찾나
  1. 맵: 흰 매트(밝고 색이 옅은 곳) 중 가장 큰 사각형의 네 모서리 → 호모그래피 → 위에서 본 맵 그림(2mm = 1px)
     웹캠이 고정이면 mat_corners_px 에 네 모서리를 적어 두면 더 안정적이다
  2. AGV: 빈 매트 사진(background_image)과 지금 화면을 비교해 달라진 곳 → 가장 큰 덩어리의 중심.
     색과 상관없이 찾으므로 차체를 실어도 된다. 카메라가 고정이어야 한다
     빈 매트 사진이 없으면 예전 방식: 어두운 곳 → 선은 열기(opening)로 지움 → 가장 큰 덩어리
  3. 방향: AGV는 선을 따라 한 방향으로만 가므로 "그 자리의 선 방향"을 쓴다 (line_loop_mm)
     선에서 멀거나(갈라진 길) 거꾸로 가면 "움직인 방향"을 쓴다: 30mm 넘게 움직였을 때만 바꿈
     마지막에 회전 속도를 제한해 화면에서 휙 돌지 않게 한다

실행 (파이썬 3.8 이상)
  pip install opencv-python numpy
  python relay_cam.py                          # 웹캠 (relay_config.json)
                                               # 휴대폰: camera_index 에 DroidCam 번호(1 등)나 영상 주소("http://…/video")
  python relay_cam.py --video 영상.mp4         # 찍어 둔 영상으로 (같은 속도로 UDP도 보냄)
  python relay_cam.py --video 영상.mp4 --out 확인.mp4 --no-udp   # 찾은 결과를 영상으로 저장
  python relay_cam.py --calibrate              # 고정 웹캠: 매트 네 모서리를 클릭해 저장 (한 번만)
  python relay_cam.py --capture-background     # 고정 웹캠: AGV를 치우고 빈 매트를 찍어 저장 (한 번만)
  카메라나 매트가 움직였으면 위 두 개를 다시 한다. 조명이 크게 바뀌면 --capture-background 만 다시

창에서 q = 끝, s = 지금 화면을 snapshot.png 로 저장
"""

import argparse
import json
import math
import os
import socket
import sys
import threading
import time
from collections import deque

try:
    import cv2
    import numpy as np
except ImportError:
    print("opencv-python 과 numpy 가 필요합니다:  pip install opencv-python numpy")
    sys.exit(1)

HERE = os.path.dirname(os.path.abspath(__file__))

DEFAULT_CONFIG = {
    "camera_index": 0,               # USB 웹캠·DroidCam 번호(0, 1 …) 또는 휴대폰 영상 주소("http://192.168.0.23:8080/video")
    "frame_size": [1280, 720],
    "map_size_mm": [1000, 1000],
    "mat_corners_px": None,          # 고정 웹캠이면 [[x,y] x4] (화면에서 왼쪽 위부터 시계 방향)
    "map_rotation": 0,               # 0/90/180/270: 맵 원점(x 오른쪽, y 위)이 화면에서 어느 쪽인지 돌림
    "mat_min_value": 150,            # 매트: 밝기(V) 이상
    "mat_max_saturation": 70,        # 매트: 채도(S) 이하
    "agv_max_value": 70,             # AGV·선: 밝기(V) 이하
    "line_width_mm": 25,             # 선 폭. 이보다 넉넉히 큰 열기로 선을 지움
    "agv_min_size_mm": 90,           # AGV로 볼 덩어리의 최소 한 변
    "agv_max_size_mm": 400,
    "background_image": None,        # 빈 매트 사진. --capture-background 가 적어 준다. 없으면 검은색으로 찾음
    "diff_light": 45,                # 빈 매트와 밝기 차이가 이보다 크면 달라진 곳 (0~255)
    "diff_color": 28,                # 빈 매트와 색 차이가 이보다 크면 달라진 곳
    "smooth_window_s": 0.8,          # 이 시간 동안의 위치 중간값을 씀 (튀는 값 거르기)
    "heading_move_mm": 30,           # 이만큼 움직였을 때만 방향을 바꿈
    "initial_yaw_deg": 0,            # 선에서 먼 곳에서 켰을 때, 처음 움직이기 전까지 쓸 방향
    "line_loop_mm": [150, 850, 150, 850, 150],  # 주행 선(모서리가 둥근 네모): 왼쪽, 오른쪽, 아래, 위, 모서리 반지름. None = 안 씀
    "line_max_dist_mm": 60,          # 선에서 이보다 멀면 움직인 방향을 씀
    "yaw_smooth_s": 0.3,             # 방향을 부드럽게 따라가는 시간. 클수록 부드럽고 늦음
    "yaw_max_deg_per_s": 60,         # 방향이 바뀌는 최고 속도
    "camera_height_mm": 0,           # 높이 보정 (둘 다 0보다 클 때만)
    "agv_top_height_mm": 0,
    "camera_foot_mm": None,          # 웹캠 바로 아래 바닥점의 맵 좌표 [x, y] (매트 밖이면 음수·1000 넘음). 없으면 맵 가운데
    "udp_host": "127.0.0.1",
    "udp_port_out": 47800,
    "rate_hz": 10,
    "show_window": True,
}

MM_PER_PX = 2.0  # 위에서 본 맵 그림의 해상도
MARGIN_MM = 100  # 빈 매트와 비교할 때 매트 바깥도 이만큼 본다 (AGV가 매트 밖으로 조금 나가므로)


def load_config(path):
    cfg = dict(DEFAULT_CONFIG)
    if os.path.exists(path):
        with open(path, encoding="utf-8") as f:
            cfg.update(json.load(f))
    else:
        print(f"[relay] {path} 없음 · 기본값을 씁니다")
    return cfg


def read_image(path):
    """한글 경로에서도 읽히게 (Windows의 cv2.imread 는 한글 경로를 못 읽음)"""
    try:
        return cv2.imdecode(np.fromfile(path, np.uint8), cv2.IMREAD_COLOR)
    except (OSError, cv2.error):
        return None


def write_image(path, image):
    ok, data = cv2.imencode(".png", image)
    if ok:
        data.tofile(path)
    return ok


def ellipse(size_px):
    return cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (size_px, size_px))


def angle_diff(a, b):
    """a - b 를 -180 ~ 180 도로"""
    return (a - b + 180.0) % 360.0 - 180.0


def loop_heading(loop, x, y):
    """(선까지 거리 mm, 그 자리의 진행 방향 도). 진행은 위에서 볼 때 반시계: 아래쪽 직선에서 +x"""
    left, right, bottom, top, r = loop
    best = None
    # 직선 네 개: 시작점, 진행 방향(도), 길이
    for sx, sy, deg, length in ((left + r, bottom, 0, right - left - 2 * r), (right, bottom + r, 90, top - bottom - 2 * r),
                                (right - r, top, 180, right - left - 2 * r), (left, top - r, 270, top - bottom - 2 * r)):
        c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
        u = min(length, max(0.0, (x - sx) * c + (y - sy) * s))
        d = math.hypot(sx + u * c - x, sy + u * s - y)
        if best is None or d < best[0]:
            best = (d, float(deg))
    # 모서리 네 개: 원의 중심, 시작 각도
    for cx, cy, start in ((right - r, bottom + r, -90), (right - r, top - r, 0), (left + r, top - r, 90), (left + r, bottom + r, 180)):
        turn = angle_diff(math.degrees(math.atan2(y - cy, x - cx)), start)
        if 0.0 <= turn <= 90.0:
            d = abs(math.hypot(x - cx, y - cy) - r)
            if d < best[0]:
                best = (d, start + turn + 90.0)
    return best


def order_corners(pts):
    """네 점을 화면 기준 왼쪽 위 · 오른쪽 위 · 오른쪽 아래 · 왼쪽 아래 순서로"""
    pts = np.asarray(pts, dtype=np.float32).reshape(4, 2)
    s, d = pts.sum(axis=1), np.diff(pts, axis=1).ravel()
    return np.array([pts[np.argmin(s)], pts[np.argmin(d)], pts[np.argmax(s)], pts[np.argmax(d)]], dtype=np.float32)


class Locator:
    def __init__(self, cfg):
        self.cfg = cfg
        self.map_w = int(cfg["map_size_mm"][0] / MM_PER_PX)
        self.map_h = int(cfg["map_size_mm"][1] / MM_PER_PX)
        self.corners = None if not cfg["mat_corners_px"] else order_corners(cfg["mat_corners_px"])
        self.fixed = self.corners is not None
        self.track = deque()       # (t, x, y) 최근 위치 (거르기 전)
        self.yaw = None
        self.anchor = None         # 마지막으로 방향을 정한 곳
        self.yaw_out = None        # 내보내는 방향 (부드럽게 만든 값)
        self.yaw_time = None
        self.top = None            # 마지막 위에서 본 맵 그림 (확인용)
        self.mask = None
        self.background = None     # 빈 매트 사진 (카메라 화면 그대로)
        self.bg_lab = None         # 빈 매트를 위에서 본 그림 (Lab)
        if cfg.get("background_image"):
            path = os.path.join(HERE, cfg["background_image"])
            self.background = read_image(path)
            if self.background is None:
                print(f"[relay] 빈 매트 사진을 읽지 못함: {path} · 검은색으로 찾습니다")
            elif not self.fixed:
                print("[relay] 빈 매트 비교에는 매트 모서리가 필요합니다. --calibrate 를 먼저 하세요 · 검은색으로 찾습니다")
                self.background = None
        if self.background is not None:
            print("[relay] AGV 찾기: 빈 매트와 비교")
        else:
            print("[relay] AGV 찾기: 검은색 (차체를 실으면 위치·방향이 틀릴 수 있음)")

    # ---- 1. 맵 ----
    def find_mat(self, hsv):
        c = self.cfg
        white = cv2.inRange(hsv, (0, 0, c["mat_min_value"]), (180, c["mat_max_saturation"], 255))
        # 매트 위의 선·색칸·AGV 구멍을 메움
        white = cv2.morphologyEx(white, cv2.MORPH_CLOSE, cv2.getStructuringElement(cv2.MORPH_RECT, (41, 41)))
        contours, _ = cv2.findContours(white, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)
        if not contours:
            return None
        biggest = max(contours, key=cv2.contourArea)
        if cv2.contourArea(biggest) < 0.05 * hsv.shape[0] * hsv.shape[1]:
            return None
        hull = cv2.convexHull(biggest)
        peri = cv2.arcLength(hull, True)
        for k in (0.02, 0.03, 0.04, 0.06):
            quad = cv2.approxPolyDP(hull, k * peri, True)
            if len(quad) == 4:
                return order_corners(quad)
        return order_corners(cv2.boxPoints(cv2.minAreaRect(hull)))

    def homography(self):
        """화면 → 위에서 본 맵 그림(px). map_rotation 으로 원점 모서리를 돌린다"""
        w, h = self.map_w, self.map_h
        # 위에서 본 그림의 왼쪽 위 · 오른쪽 위 · 오른쪽 아래 · 왼쪽 아래
        dst = np.array([[0, 0], [w, 0], [w, h], [0, h]], dtype=np.float32)
        shift = (int(self.cfg["map_rotation"]) // 90) % 4
        src = np.roll(self.corners, -shift, axis=0)
        return cv2.getPerspectiveTransform(src, dst)

    # ---- 2. AGV ----
    def find_by_background(self, frame):
        """빈 매트와 달라진 곳에서 AGV를 찾는다. (맵 그림 px x, y) 또는 None"""
        c = self.cfg
        m = int(MARGIN_MM / MM_PER_PX)
        size = (self.map_w + 2 * m, self.map_h + 2 * m)
        hmat = np.array([[1, 0, m], [0, 1, m], [0, 0, 1]], dtype=np.float64) @ self.homography()
        if self.bg_lab is None:
            bh, bw = self.background.shape[:2]
            if (bw, bh) != (frame.shape[1], frame.shape[0]):
                print(f"\n[relay] 빈 매트 사진 크기({bw}x{bh})가 화면({frame.shape[1]}x{frame.shape[0]})과 다름"
                      " · --capture-background 를 다시 하세요. 검은색으로 찾습니다")
                self.background = None
                return None
            self.bg_lab = cv2.cvtColor(cv2.warpPerspective(self.background, hmat, size), cv2.COLOR_BGR2LAB).astype(np.int16)
            # 카메라 화면 밖은 비교하지 않음
            seen = cv2.warpPerspective(np.full((bh, bw), 255, np.uint8), hmat, size)
            self.seen = cv2.erode(seen, ellipse(9), borderValue=0) == 255
        big = cv2.warpPerspective(frame, hmat, size)
        self.top = big[m:m + self.map_h, m:m + self.map_w]

        diff = cv2.cvtColor(big, cv2.COLOR_BGR2LAB).astype(np.int16) - self.bg_lab
        # 자동 노출 등으로 화면 전체가 조금 밝아지거나 어두워진 만큼은 뺌 (AGV는 맵의 일부라 중간값에 영향이 작음)
        diff -= np.median(diff[m:-m:8, m:-m:8].reshape(-1, 3), axis=0).astype(np.int16)
        diff = np.abs(diff)
        changed = (diff[..., 0] > c["diff_light"]) | (diff[..., 1] + diff[..., 2] > c["diff_color"])
        mask = (changed & self.seen).astype(np.uint8) * 255
        # 잡음 지우기 → AGV 조각 잇기 → 안테나처럼 얇은 것 지우기
        mask = cv2.morphologyEx(mask, cv2.MORPH_OPEN, ellipse(5))
        mask = cv2.morphologyEx(mask, cv2.MORPH_CLOSE, ellipse(25))
        mask = cv2.morphologyEx(mask, cv2.MORPH_OPEN, ellipse(31))
        self.mask = mask[m:m + self.map_h, m:m + self.map_w]
        center = self.biggest_blob(mask)
        return None if center is None else (center[0] - m, center[1] - m)

    def find_by_black(self, frame):
        """예전 방식: 어두운 곳에서 선을 지우고 AGV를 찾는다"""
        c = self.cfg
        top = cv2.warpPerspective(frame, self.homography(), (self.map_w, self.map_h))
        self.top = top
        top_hsv = cv2.cvtColor(top, cv2.COLOR_BGR2HSV)
        dark = cv2.inRange(top_hsv, (0, 0, 0), (180, 255, c["agv_max_value"]))
        # 매트 테두리 10mm는 버림 (바깥 바닥이 섞이지 않게)
        edge = int(10 / MM_PER_PX)
        dark[:edge, :] = 0; dark[-edge:, :] = 0; dark[:, :edge] = 0; dark[:, -edge:] = 0
        # AGV 몸통의 틈을 메운 뒤, 선 폭보다 큰 열기로 선을 지움
        dark = cv2.morphologyEx(dark, cv2.MORPH_CLOSE, ellipse(9))
        k = int(c["line_width_mm"] * 2.2 / MM_PER_PX) | 1
        self.mask = cv2.morphologyEx(dark, cv2.MORPH_OPEN, ellipse(k))
        return self.biggest_blob(self.mask)

    def biggest_blob(self, mask):
        """크기가 AGV만 한 덩어리 중 가장 큰 것의 중심 (px)"""
        c = self.cfg
        n, _, stats, cents = cv2.connectedComponentsWithStats(mask)
        lo = (c["agv_min_size_mm"] / MM_PER_PX) ** 2
        hi = (c["agv_max_size_mm"] / MM_PER_PX) ** 2
        best = None
        for i in range(1, n):
            area = stats[i, cv2.CC_STAT_AREA]
            if lo <= area <= hi and (best is None or area > stats[best, cv2.CC_STAT_AREA]):
                best = i
        return None if best is None else tuple(cents[best])

    def process(self, frame, t):
        if not self.fixed:
            found = self.find_mat(cv2.cvtColor(frame, cv2.COLOR_BGR2HSV))
            if found is not None:
                # 손떨림·잡음에 덜 흔들리게 부드럽게 따라감
                self.corners = found if self.corners is None else self.corners * 0.7 + found * 0.3
        if self.corners is None:
            return None

        center = self.find_by_background(frame) if self.background is not None else self.find_by_black(frame)
        if center is None:
            return None

        # 맵 mm: x 오른쪽, y 위쪽 (그림의 아래쪽이 y = 0)
        x = center[0] * MM_PER_PX
        y = self.cfg["map_size_mm"][1] - center[1] * MM_PER_PX
        x, y = self.height_correct(x, y)

        # 최근 위치의 중간값 (한두 번 튄 값은 버려짐)
        self.track.append((t, x, y))
        while self.track and t - self.track[0][0] > self.cfg["smooth_window_s"]:
            self.track.popleft()
        x, y = (float(v) for v in np.median([p[1:] for p in self.track], axis=0))
        self.update_heading(x, y)
        return x, y, self.smooth_heading(self.pick_heading(x, y), t)

    # ---- 3. 방향 ----
    def update_heading(self, x, y):
        """마지막으로 방향을 정한 곳에서 heading_move_mm 넘게 움직였을 때만 그 방향으로 바꾼다"""
        if self.anchor is None:
            self.anchor = (x, y)
        dx, dy = x - self.anchor[0], y - self.anchor[1]
        if math.hypot(dx, dy) >= self.cfg["heading_move_mm"]:
            self.yaw = math.degrees(math.atan2(dy, dx))
            self.anchor = (x, y)

    def pick_heading(self, x, y):
        """선 위에 있으면 선 방향, 아니면 움직인 방향"""
        loop = self.cfg["line_loop_mm"]
        if loop:
            dist, line_yaw = loop_heading(loop, x, y)
            backward = self.yaw is not None and abs(angle_diff(self.yaw, line_yaw)) > 90
            if dist <= self.cfg["line_max_dist_mm"] and not backward:
                return line_yaw
        return float(self.yaw if self.yaw is not None else self.cfg["initial_yaw_deg"])

    def smooth_heading(self, target, t):
        """목표 방향으로 부드럽게, 정해진 속도 안에서 돈다"""
        if self.yaw_out is None:
            self.yaw_out = target
        else:
            dt = max(0.0, t - self.yaw_time)
            step = angle_diff(target, self.yaw_out) * (1.0 - math.exp(-dt / max(self.cfg["yaw_smooth_s"], 1e-3)))
            limit = self.cfg["yaw_max_deg_per_s"] * dt
            self.yaw_out += max(-limit, min(limit, step))
        self.yaw_time = t
        self.yaw_out = angle_diff(self.yaw_out, 0.0)
        return self.yaw_out

    def height_correct(self, x, y):
        """높이 보정: 웹캠 바로 아래 바닥점 기준 거리 × (H − h) / H.
        AGV 윗면은 바닥보다 높아서 웹캠에서 먼 쪽으로 밀려 보인다. 비스듬히 단 웹캠일수록 크다"""
        big_h, small_h = self.cfg["camera_height_mm"], self.cfg["agv_top_height_mm"]
        if big_h <= 0 or small_h <= 0 or small_h >= big_h:
            return x, y
        foot = self.cfg.get("camera_foot_mm")
        cx, cy = (foot[0], foot[1]) if foot else (self.cfg["map_size_mm"][0] / 2.0, self.cfg["map_size_mm"][1] / 2.0)
        k = (big_h - small_h) / big_h
        return cx + (x - cx) * k, cy + (y - cy) * k


def draw(frame, loc, result):
    view = frame.copy()
    if loc.corners is not None:
        cv2.polylines(view, [loc.corners.astype(np.int32)], True, (0, 200, 0), 3)
        # 맵 원점(x 0, y 0) 모서리 표시
        inv = np.linalg.inv(loc.homography())
        o = cv2.perspectiveTransform(np.array([[[0, loc.map_h]]], dtype=np.float32), inv)[0][0]
        cv2.circle(view, (int(o[0]), int(o[1])), 14, (0, 0, 255), -1)
    top = loc.top.copy() if loc.top is not None else np.zeros((loc.map_h, loc.map_w, 3), np.uint8)
    if loc.top is not None and loc.mask is not None:  # AGV로 본 곳을 초록으로
        area = loc.mask > 0
        top[area] = (top[area] * 0.6 + np.array([0, 100, 0])).astype(np.uint8)
    if result:
        x, y, yaw = result
        px, py = int(x / MM_PER_PX), int(loc.map_h - y / MM_PER_PX)
        for (_, tx, ty) in loc.track:
            cv2.circle(top, (int(tx / MM_PER_PX), int(loc.map_h - ty / MM_PER_PX)), 3, (255, 128, 0), -1)
        cv2.circle(top, (px, py), 10, (0, 0, 255), -1)
        if loc.yaw_out is not None:
            ex = px + int(45 * math.cos(math.radians(yaw)))
            ey = py - int(45 * math.sin(math.radians(yaw)))
            cv2.arrowedLine(top, (px, py), (ex, ey), (0, 0, 255), 3, tipLength=0.35)
        text = f"x {x:.0f}  y {y:.0f} mm  yaw {yaw:.0f}"
    else:
        text = "AGV not found (ok:0)"
    cv2.putText(top, text, (8, 24), cv2.FONT_HERSHEY_SIMPLEX, 0.6, (0, 0, 255), 2)
    # 왼쪽: 카메라 화면 (위에서 본 그림 높이에 맞춤), 오른쪽: 위에서 본 맵
    scale = top.shape[0] / view.shape[0]
    view = cv2.resize(view, (int(view.shape[1] * scale), top.shape[0]))
    return np.hstack([view, top])


class LatestFrame:
    """네트워크 영상(휴대폰)은 처리보다 빨리 쌓이면 점점 늦어지므로, 따로 계속 읽고 가장 최근 장만 남긴다"""

    def __init__(self, url):
        self.cap = cv2.VideoCapture(url)
        self.cap.set(cv2.CAP_PROP_BUFFERSIZE, 1)
        self.lock = threading.Lock()
        self.frame, self.fresh, self.running = None, False, True
        self.thread = threading.Thread(target=self._loop, daemon=True)
        self.thread.start()

    def _loop(self):
        while self.running:
            ok, frame = self.cap.read()
            if not ok:
                time.sleep(0.1)  # 끊김: 잠깐 쉬고 다시 (Wi-Fi가 돌아오면 이어짐)
                continue
            with self.lock:
                self.frame, self.fresh = frame, True

    def isOpened(self):
        return self.cap.isOpened()

    def set(self, *args):
        return False

    def read(self):
        # 새 장이 올 때까지 최대 0.5초 기다림. 없으면 실패 → hb cam:0
        end = time.monotonic() + 0.5
        while time.monotonic() < end:
            with self.lock:
                if self.fresh:
                    self.fresh = False
                    return True, self.frame.copy()
            time.sleep(0.005)
        return False, None

    def release(self):
        self.running = False
        self.thread.join(timeout=1.0)
        self.cap.release()


def open_source(source, cfg):
    """(cap, 파일인지). 정수 = 웹캠 번호, http(s)/rtsp = 휴대폰 영상, 나머지 = 영상 파일"""
    if isinstance(source, int):
        cap = cv2.VideoCapture(source, cv2.CAP_DSHOW if os.name == "nt" else cv2.CAP_ANY)
        cap.set(cv2.CAP_PROP_FRAME_WIDTH, cfg["frame_size"][0])
        cap.set(cv2.CAP_PROP_FRAME_HEIGHT, cfg["frame_size"][1])
        return cap, False
    if str(source).lower().startswith(("http://", "https://", "rtsp://")):
        return LatestFrame(source), False
    return cv2.VideoCapture(source), True


def camera_source(cfg):
    value = cfg["camera_index"]
    return int(value) if str(value).strip().isdigit() else str(value)


def run(cfg, source, out_path=None, use_udp=True):
    cap, is_file = open_source(source, cfg)
    if is_file:
        fps = cap.get(cv2.CAP_PROP_FPS) or 30.0
    else:
        fps = 30.0
    if not cap.isOpened():
        print(f"[relay] {source} 을 열지 못함" + ("" if is_file else
              " (웹캠: 다른 프로그램이 쓰는 중? 번호를 1로? / 휴대폰: 같은 Wi-Fi인지, 주소를 브라우저에서 열어 보기)"))

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM) if use_udp else None
    dest = (cfg["udp_host"], int(cfg["udp_port_out"]))
    loc = Locator(cfg)
    period = 1.0 / float(cfg["rate_hz"])
    writer = None
    seq, frame_no, found_count = 0, 0, 0
    last = (0.0, 0.0, 0.0)
    wall0 = time.monotonic()
    next_send, next_hb = 0.0, 0.0
    if use_udp:
        print(f"[relay] UDP → {dest[0]}:{dest[1]} · cam {cfg['rate_hz']}Hz")

    def send(obj):
        if sock:
            sock.sendto(json.dumps(obj, separators=(",", ":")).encode("utf-8"), dest)

    try:
        while True:
            ok_frame, frame = cap.read() if cap.isOpened() else (False, None)
            if is_file and not ok_frame:
                break
            # 시각: 영상이면 영상 속 시각, 웹캠이면 실제 시각
            t = frame_no / fps if is_file else time.monotonic() - wall0
            frame_no += 1

            result = loc.process(frame, t) if ok_frame else None
            found_count += 1 if result else 0

            if t >= next_send and ok_frame:
                next_send = max(next_send + period, t)
                seq += 1
                if result:
                    last = result
                    send({"t": "cam", "seq": seq, "x": round(result[0], 1), "y": round(result[1], 1),
                          "yaw": round(result[2], 1), "ok": 1})
                else:
                    send({"t": "cam", "seq": seq, "x": round(last[0], 1), "y": round(last[1], 1),
                          "yaw": round(last[2], 1), "ok": 0})
                if out_path:
                    view = draw(frame, loc, result)
                    if writer is None:
                        writer = cv2.VideoWriter(out_path, cv2.VideoWriter_fourcc(*"mp4v"), cfg["rate_hz"],
                                                 (view.shape[1], view.shape[0]))
                    writer.write(view)

            if t >= next_hb:
                next_hb = t + 1.0
                send({"t": "hb", "cam": 1 if ok_frame else 0, "mqtt": 0})

            if cfg["show_window"] and ok_frame:
                cv2.imshow("relay_cam", draw(frame, loc, result))
                key = cv2.waitKey(1) & 0xFF
                if key == ord("q"):
                    break
                if key == ord("s"):
                    cv2.imwrite(os.path.join(HERE, "snapshot.png"), frame)
                    print("\n[relay] snapshot.png 저장")
            elif not ok_frame:
                time.sleep(0.2)

            # 영상이면 실제 속도로 (UDP를 보낼 때만)
            if is_file and use_udp:
                lag = t - (time.monotonic() - wall0)
                if lag > 0:
                    time.sleep(lag)

            sys.stdout.write(f"\r[relay] cam {seq:5d} · " + (
                f"x {result[0]:5.0f} y {result[1]:5.0f} yaw {result[2]:5.0f}" if result else "AGV 안 보임           ") + "   ")
            sys.stdout.flush()
    except KeyboardInterrupt:
        pass
    finally:
        cap.release()
        if writer:
            writer.release()
        cv2.destroyAllWindows()
        if sock:
            sock.close()
        if frame_no:
            print(f"\n[relay] 끝 · 프레임 {frame_no} 중 AGV 찾음 {found_count} ({100 * found_count / frame_no:.0f}%)")


def calibrate(cfg, source, config_path):
    """첫 화면에서 매트 네 모서리를 마우스로 찍어 relay_config.json 의 mat_corners_px 에 저장 (고정 웹캠용)"""
    cap, _ = open_source(source, cfg)
    ok, frame = False, None
    for _ in range(10):  # 웹캠은 처음 몇 장이 어두움
        ok, frame = cap.read()
    cap.release()
    if not ok:
        print("[relay] 화면을 읽지 못함")
        return
    points = []

    def on_click(event, x, y, flags, param):
        if event == cv2.EVENT_LBUTTONDOWN and len(points) < 4:
            points.append([x, y])

    cv2.namedWindow("calibrate", cv2.WINDOW_NORMAL)
    cv2.setMouseCallback("calibrate", on_click)
    print("[relay] 매트의 네 모서리를 클릭하세요 (순서 상관없음). r = 다시, Enter = 저장, q = 취소")
    while True:
        view = frame.copy()
        for pt in points:
            cv2.circle(view, tuple(pt), 8, (0, 0, 255), -1)
        if len(points) == 4:
            cv2.polylines(view, [order_corners(points).astype(np.int32)], True, (0, 200, 0), 2)
        cv2.imshow("calibrate", view)
        key = cv2.waitKey(30) & 0xFF
        if key == ord("r"):
            points.clear()
        elif key == ord("q"):
            cv2.destroyAllWindows()
            return
        elif key in (13, 10) and len(points) == 4:
            break
    cv2.destroyAllWindows()
    saved = {}
    if os.path.exists(config_path):
        with open(config_path, encoding="utf-8") as f:
            saved = json.load(f)
    saved["mat_corners_px"] = order_corners(points).round(1).tolist()
    with open(config_path, "w", encoding="utf-8") as f:
        json.dump(saved, f, ensure_ascii=False, indent=2)
    print(f"[relay] 저장: mat_corners_px = {saved['mat_corners_px']}")


def capture_background(cfg, source, config_path):
    """AGV를 치운 빈 매트를 약 2초 찍어 중간값 한 장으로 저장하고 relay_config.json 의 background_image 에 적는다"""
    cap, _ = open_source(source, cfg)
    frames = []
    for i in range(90):
        ok, frame = cap.read()
        if ok and i >= 30 and i % 3 == 0:  # 처음 1초는 노출이 자리 잡는 동안이라 버림
            frames.append(frame)
    cap.release()
    if len(frames) < 5:
        print("[relay] 화면을 읽지 못함")
        return
    name = "mat_background.png"
    if not write_image(os.path.join(HERE, name), np.median(np.array(frames), axis=0).astype(np.uint8)):
        print("[relay] 빈 매트 사진을 저장하지 못함")
        return
    saved = {}
    if os.path.exists(config_path):
        with open(config_path, encoding="utf-8") as f:
            saved = json.load(f)
    saved["background_image"] = name
    with open(config_path, "w", encoding="utf-8") as f:
        json.dump(saved, f, ensure_ascii=False, indent=2)
    print(f"[relay] 저장: {name} (열어서 AGV나 손이 찍히지 않았는지 확인하세요)")
    if not saved.get("mat_corners_px"):
        print("[relay] 매트 모서리가 아직 없습니다. --calibrate 도 해야 빈 매트 비교를 씁니다")


def main():
    ap = argparse.ArgumentParser(description="웹캠 중계 v0 (마커 없이 → UDP cam)")
    ap.add_argument("--config", default=os.path.join(HERE, "relay_config.json"))
    ap.add_argument("--video", help="웹캠 대신 찍어 둔 영상")
    ap.add_argument("--out", help="찾은 결과를 그린 영상으로 저장 (예: 확인.mp4)")
    ap.add_argument("--no-udp", action="store_true", help="UDP를 보내지 않음 (영상 확인만)")
    ap.add_argument("--no-window", action="store_true")
    ap.add_argument("--calibrate", action="store_true", help="매트 네 모서리를 클릭해 설정 파일에 저장 (고정 웹캠)")
    ap.add_argument("--capture-background", action="store_true", help="AGV를 치운 빈 매트를 찍어 저장 (고정 웹캠)")
    args = ap.parse_args()
    cfg = load_config(args.config)
    if args.calibrate:
        calibrate(cfg, args.video if args.video else camera_source(cfg), args.config)
        return
    if args.capture_background:
        capture_background(cfg, args.video if args.video else camera_source(cfg), args.config)
        return
    if args.no_window:
        cfg["show_window"] = False
    run(cfg, args.video if args.video else camera_source(cfg), args.out, not args.no_udp)


if __name__ == "__main__":
    main()
