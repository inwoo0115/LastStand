# 보스 상반신 애니메이션 생성 스크립트 (에디터 Python 전용, 게임에는 포함되지 않음)
# 컴포넌트 공간: 정면 +Y, 오른쪽 -X, 위 +Z, 바닥 = 골반 높이(z 93)
import math
import unreal

SKEL = '/Game/Fab/Fab_Animation/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin_Skeleton'
OUT_DIR = '/Game/Resource'

FPS = 30

# ---------- 수학 ----------
def add(a, b): return [x + y for x, y in zip(a, b)]
def sub(a, b): return [x - y for x, y in zip(a, b)]
def mul(a, s): return [x * s for x in a]
def dot(a, b): return sum(x * y for x, y in zip(a, b))
def cross(a, b): return [a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]]
def length(a): return math.sqrt(dot(a, a))
def norm(a): return mul(a, 1.0 / max(length(a), 1e-8))
def ortho(v, axis): return norm(sub(v, mul(axis, dot(v, axis))))
def lerp(a, b, t): return [x + (y - x) * t for x, y in zip(a, b)]

def qmul(a, b):
    ax, ay, az, aw = a; bx, by, bz, bw = b
    return [aw*bx+ax*bw+ay*bz-az*by, aw*by-ax*bz+ay*bw+az*bx, aw*bz+ax*by-ay*bx+az*bw, aw*bw-ax*bx-ay*by-az*bz]
def qinv(q): return [-q[0], -q[1], -q[2], q[3]]
def qrot(q, v): return qmul(qmul(q, [v[0], v[1], v[2], 0.0]), qinv(q))[:3]
def qaxis(axis, deg):
    h = math.radians(deg) * 0.5
    return mul(norm(axis), math.sin(h)) + [math.cos(h)]
def qbasis(x, y, z):  # 열벡터 x,y,z → 쿼터니언
    m = [[x[0], y[0], z[0]], [x[1], y[1], z[1]], [x[2], y[2], z[2]]]
    tr = m[0][0] + m[1][1] + m[2][2]
    if tr > 0:
        s = math.sqrt(tr + 1) * 2
        q = [(m[2][1]-m[1][2])/s, (m[0][2]-m[2][0])/s, (m[1][0]-m[0][1])/s, s/4]
    elif m[0][0] > m[1][1] and m[0][0] > m[2][2]:
        s = math.sqrt(1 + m[0][0] - m[1][1] - m[2][2]) * 2
        q = [s/4, (m[0][1]+m[1][0])/s, (m[0][2]+m[2][0])/s, (m[2][1]-m[1][2])/s]
    elif m[1][1] > m[2][2]:
        s = math.sqrt(1 + m[1][1] - m[0][0] - m[2][2]) * 2
        q = [(m[0][1]+m[1][0])/s, s/4, (m[1][2]+m[2][1])/s, (m[0][2]-m[2][0])/s]
    else:
        s = math.sqrt(1 + m[2][2] - m[0][0] - m[1][1]) * 2
        q = [(m[0][2]+m[2][0])/s, (m[1][2]+m[2][1])/s, s/4, (m[1][0]-m[0][1])/s]
    n = math.sqrt(sum(c*c for c in q))
    return [c / n for c in q]
def frame(d, side):  # d 방향 + 보조축 → 직교 기저 회전
    x = norm(d); y = ortho(side, x)
    return qbasis(x, y, cross(x, y))
def twist_x(q):  # X축 비틀림 각도(도)
    a = math.degrees(2 * math.atan2(q[0], q[3]))
    return (a + 180) % 360 - 180

# ---------- 레퍼런스 포즈 ----------
skel = unreal.load_asset(SKEL)
APE = unreal.AnimPoseExtensions
ref = APE.get_reference_pose(skel)
RL, RP, RQ, LT = {}, {}, {}, {}
for n in [str(b) for b in APE.get_bone_names(ref)]:
    l = APE.get_bone_pose(ref, n, unreal.AnimPoseSpaces.LOCAL)
    w = APE.get_bone_pose(ref, n, unreal.AnimPoseSpaces.WORLD)
    RL[n] = [l.rotation.x, l.rotation.y, l.rotation.z, l.rotation.w]
    LT[n] = [l.translation.x, l.translation.y, l.translation.z]
    RQ[n] = [w.rotation.x, w.rotation.y, w.rotation.z, w.rotation.w]
    RP[n] = [w.translation.x, w.translation.y, w.translation.z]

SPINE = ['spine_01', 'spine_02', 'spine_03', 'spine_04', 'spine_05']
FINGERS = ['index', 'middle', 'ring', 'pinky']

# ---------- 컨트롤 포즈 ----------
# torso [앞(+)/뒤(-), 오른쪽으로 비틂(+), 왼쪽으로 기움(+)] / head [숙임(+), 오른쪽(+)] / hand 손목 위치, pole 팔꿈치 방향, thumb 엄지쪽 방향
# aim [상체 yaw, 상체 숙임, 머리 yaw, 머리 숙임] — 에임 오프셋용 추가 회전
IDLE = dict(torso=[13, 4, 0], head=[6, 0], clav_r=[4, 8], clav_l=[4, 8], aim=[0, 0, 0, 0],
            hand_r=[-27, 37, 121], pole_r=[-0.9, -0.3, -0.5], thumb_r=[0.45, -0.1, 1], bend_r=[0, 0, 0], fist_r=[0.62],
            hand_l=[27, 40, 118], pole_l=[0.9, -0.3, -0.5], thumb_l=[-0.45, -0.1, 1], bend_l=[0, 0, 0], fist_l=[0.58])
UP = dict(IDLE, torso=[-4, 14, 3], clav_r=[14, 0], clav_l=[-1, 8],
          hand_r=[-40, 8, 146], pole_r=[-0.8, 0.0, -0.3], thumb_r=[0.3, -0.8, 0.6], fist_r=[0.95],
          hand_l=[27, 39, 122], fist_l=[0.5])
APEX = dict(IDLE, torso=[-20, 22, 6], head=[6, 0], clav_r=[25, 0], clav_l=[-3, 8],
            hand_r=[-17, -23, 174], pole_r=[-0.6, 0.6, 0.5], thumb_r=[0, -1, -0.4], fist_r=[1.0],
            hand_l=[25, 36, 126], pole_l=[0.8, -0.2, -0.6], thumb_l=[-0.4, -0.1, 1], fist_l=[0.45])
APEX_HOLD = dict(APEX, torso=[-25, 25, 7], hand_r=[-16, -27, 171], hand_l=[26, 37, 128])
IMPACT = dict(IDLE, torso=[56, -16, 0], head=[16, 0], clav_r=[-4, 14], clav_l=[6, 0],
              hand_r=[-5, 56, 99.5], pole_r=[-0.8, -0.1, 0.6], thumb_r=[0, 0, 1], bend_r=[0, 0, 0.62], fist_r=[1.0],
              hand_l=[33, 30, 99.3], pole_l=[0.9, -0.6, 0.4], thumb_l=[-1, 0.2, 0], bend_l=[0, 0.7, 0.85], fist_l=[0.15])
DOWN = dict(IMPACT, torso=[16, 2, 2], head=[10, 0], clav_r=[14, 6],
            hand_r=[-16, 35, 167], pole_r=[-0.8, 0.2, -0.2], thumb_r=[0, -0.8, 0.6], hand_l=[31, 33, 117], fist_l=[0.35],
            thumb_l=[-0.7, 0, 0.7], bend_l=[0, 0.2, 0.3], bend_r=[0, 0, 0.1])
SWING = dict(IMPACT, torso=[36, -7, 1], head=[13, 0], clav_r=[6, 10], hand_r=[-13, 58, 139], pole_r=[-0.8, 0, 0.3],   # 팔을 편 채 앞으로 크게 휘두름
             thumb_r=[0, -0.4, 1], bend_r=[0, 0, 0.35], hand_l=[32, 31, 107], fist_l=[0.25], thumb_l=[-0.85, 0.1, 0.35], bend_l=[0, 0.45, 0.55])
SQUASH = dict(IMPACT, torso=[62, -18, 0], head=[24, 0], clav_r=[2, 16])   # 충격으로 상체가 더 눌림
REBOUND = dict(IMPACT, torso=[52, -14, 0], head=[13, 0])                  # 반동

def ease(t): return t * t * (3 - 2 * t)
SLAM_FRAMES = 72
def slam_keys(t_apex, t_hold, t_down, t_mid, e_down):
    return [(0, IDLE, ease), (12, UP, lambda t: t * t), (t_apex, APEX, lambda t: 1 - (1 - t) ** 2), (t_hold, APEX_HOLD, ease),
            (t_down, DOWN, e_down), (t_mid, SWING, lambda t: t), (37, IMPACT, lambda t: t), (39, SQUASH, lambda t: 1 - (1 - t) ** 2),
            (43, REBOUND, ease), (48, IMPACT, ease), (72, IDLE, ease)]
# 몸통/왼팔이 먼저 풀리고 오른손이 뒤따르도록 타이밍을 분리
SLAM_BODY = slam_keys(23, 29, 34, 35.5, lambda t: t * t)
SLAM_HAND = slam_keys(24, 32, 35, 36, lambda t: t ** 1.6)
HAND_CH = ('hand_r', 'pole_r', 'thumb_r', 'bend_r', 'fist_r')

def key_at(keys, f, ch):
    for (f0, a, _), (f1, b, e) in zip(keys, keys[1:]):
        if f <= f1: return lerp(a[ch], b[ch], e((f - f0) / float(f1 - f0)))
    return keys[-1][1][ch]
def slam_at(f): return {ch: key_at(SLAM_HAND if ch in HAND_CH else SLAM_BODY, f, ch) for ch in IDLE}

IDLE_FRAMES = 120
def idle_at(f):
    def w(cycles, phase, amp):  # 0프레임에서 0이 되는 루프 파형 → 0프레임 = IDLE 포즈
        a = 2 * math.pi * cycles * f / IDLE_FRAMES
        return amp * (math.sin(a + phase) - math.sin(phase))
    c = dict(IDLE)
    c['torso'] = add(IDLE['torso'], [w(1, 0, 2.2), w(1, 1.3, 1.6), w(1, 2.2, 1.5)])
    c['head'] = add(IDLE['head'], [w(1, -0.8, 1.4), w(1, 0.6, 1.5)])
    br = w(2, 0.3, 1.3)  # 호흡
    c['clav_r'] = add(IDLE['clav_r'], [w(1, -0.4, 1.5) + br, 0]); c['clav_l'] = add(IDLE['clav_l'], [w(1, -0.9, 1.5) + br, 0])
    c['hand_r'] = add(IDLE['hand_r'], [w(1, 0.9, 1.0), w(1, -0.6, 1.7), w(1, -1.0, 2.3)])
    c['hand_l'] = add(IDLE['hand_l'], [w(1, 0.2, 1.0), w(1, -1.5, 1.6), w(1, -2.0, 2.2)])
    c['fist_r'] = [IDLE['fist_r'][0] + w(1, -0.5, 0.04)]; c['fist_l'] = [IDLE['fist_l'][0] + w(1, -1.4, 0.04)]
    return c

AO_YAWS, AO_PITCHES = (-60, 0, 60), (-60, -30, 0, 30)
def aim_pose(yaw, pitch):  # yaw +오른쪽, pitch +위 (언리얼 컨트롤 회전 부호)
    down = -pitch
    return dict(IDLE, aim=[yaw * 0.55, down * (0.45 if down > 0 else 0.4), yaw, down])

# ---------- 포즈 풀이 ----------
ID = [0.0, 0.0, 0.0, 1.0]
def solve(c, info=None):
    Q, P, L = {}, {}, {}
    def place(n, parent, comp_q=None):
        P[n] = add(P[parent], qrot(Q[parent], LT[n]))
        Q[n] = comp_q if comp_q else qmul(Q[parent], RL[n])
        L[n] = qmul(qinv(Q[parent]), Q[n])
    P['pelvis'], Q['pelvis'] = RP['pelvis'], RQ['pelvis']
    lean, tw, side = c['torso']; ay, al, hy, hl = c['aim']
    def aimq(y, l): return qmul(qaxis([0, 0, 1], y), qaxis([1, 0, 0], -l))  # 먼저 숙이고 바라보는 방향으로 돌림
    def torso(w):
        b = qmul(qaxis([1, 0, 0], -lean * w), qmul(qaxis([0, 1, 0], side * w), qaxis([0, 0, 1], tw * w)))
        return qmul(aimq(ay * w, al * w), b)
    prev = 'pelvis'
    for i, n in enumerate(SPINE):
        place(n, prev, qmul(torso((i + 1) / 5.0), RQ[n])); prev = n
    for n, w in (('neck_01', 0.35), ('neck_02', 0.65), ('head', 1.0)):
        k = 1 - w
        b = qmul(qaxis([1, 0, 0], -(lean*k + c['head'][0]*w)), qmul(qaxis([0, 1, 0], side*k), qaxis([0, 0, 1], tw*k + c['head'][1]*w)))
        place(n, prev, qmul(qmul(aimq(ay*k + hy*w, al*k + hl*w), b), RQ[n])); prev = n
    arm = aimq(ay * 0.85, al * 0.55)  # 손은 상체 에임을 일부만 따라감
    arm = qmul(qaxis([0, 0, 1], c.get('swing', [0])[0]), arm)  # 턴 중 팔 관성
    def aimed(p): return add(RP['pelvis'], qrot(arm, sub(p, RP['pelvis'])))
    for s, sg in (('r', 1), ('l', -1)):
        up, fwd = c['clav_' + s]
        cl, ua, la, ha = 'clavicle_' + s, 'upperarm_' + s, 'lowerarm_' + s, 'hand_' + s
        cd = qmul(torso(1.0), qmul(qaxis([0, 1, 0], sg * up), qaxis([0, 0, 1], -sg * fwd)))
        place(cl, 'spine_05', qmul(cd, RQ[cl]))
        S = add(P[cl], qrot(Q[cl], LT[ua]))
        a, b = length(LT[la]), length(LT[ha])
        v = sub(aimed(c['hand_' + s]), S); dist = length(v); d = min(dist, (a + b) * 0.985); v = norm(v)
        ca = max(-1, min(1, (a*a + d*d - b*b) / (2*a*d)))
        pole = ortho(qrot(arm, c['pole_' + s]), v)
        E = add(S, add(mul(v, a * ca), mul(pole, a * math.sqrt(1 - ca*ca))))
        H = add(S, mul(v, d))
        rn = cross(sub(RP[la], RP[ua]), sub(RP[ha], RP[la])); tn = cross(sub(E, S), sub(H, E))
        def limb(bone, r0, r1, t0, t1):
            return qmul(qmul(frame(sub(t1, t0), tn), qinv(frame(sub(r1, r0), rn))), RQ[bone])
        place(ua, cl, limb(ua, RP[ua], RP[la], S, E))
        place(la, ua, limb(la, RP[la], RP[ha], E, H))
        mid, idx, pk = 'middle_01_' + s, 'index_metacarpal_' + s, 'pinky_metacarpal_' + s
        fd = norm(add(norm(sub(H, E)), qrot(arm, c['bend_' + s])))
        rf = frame(sub(RP[mid], RP[ha]), sub(RP[idx], RP[pk]))
        place(ha, la, qmul(qmul(frame(fd, qrot(arm, c['thumb_' + s])), qinv(rf)), RQ[ha]))
        roll = twist_x(qmul(L[ha], qinv(RL[ha])))
        for n, w in (('lowerarm_twist_01_' + s, 0.75), ('lowerarm_twist_02_' + s, 0.4)):
            L[n] = qmul(qaxis([1, 0, 0], roll * w), RL[n])
        uroll = twist_x(qmul(L[ua], qinv(RL[ua])))
        for n, w in (('upperarm_twist_01_' + s, -0.7), ('upperarm_twist_02_' + s, -0.35)):
            L[n] = qmul(qaxis([1, 0, 0], uroll * w), RL[n])
        g = c['fist_' + s][0]
        for f in FINGERS:
            for j, ang in (('01', 58), ('02', 62), ('03', 42)):
                n = '%s_%s_%s' % (f, j, s)
                L[n] = qmul(RL[n], qaxis([0, 0, 1], -ang * g))
        for j, ang in (('02', 28), ('03', 38)):
            n = 'thumb_%s_%s' % (j, s)
            L[n] = qmul(RL[n], qaxis([0, 0, 1], -ang * g))
        if info is not None:
            info[s] = 'need %.0f/%.0f elbow %.0f roll %.0f' % (dist, a + b, math.degrees(math.acos(max(-1, min(1, dot(norm(sub(S, E)), norm(sub(H, E))))))), roll)
    return L

# ---------- 제자리 턴 (루트 모션 없음, 각도 + = 오른쪽) ----------
# 실제 회전은 ALSEnemyBase::Tick의 RInterpTo(TurnInterpSpeed)가 담당하고, ABP가 몸통을 VISUAL_INTERP로 한 번 더 늦게 따라가게 함.
# 여기서는 그 회전 속도 곡선에 맞춘 기울기 + 팔 관성 + 정착만 담당. 값을 바꾸면 BP/ABP 설정과 함께 맞출 것
TURN_INTERP, VISUAL_INTERP = 2.0, 3.0
TURNS = {'R90': (90, 60), 'L90': (-90, 60), 'R180': (180, 78), 'L180': (-180, 78)}
TURN_SETTLE = 14  # 정착 프레임
def clamp01(t): return max(0.0, min(1.0, t))
def turn_curves(angle, frames):
    sg = 1 if angle > 0 else -1
    s, k = TURN_INTERP, VISUAL_INTERP
    peak_t = math.log(k / s) / (k - s)
    peak = math.exp(-s * peak_t) - math.exp(-k * peak_t)
    def root(f):  # 화면에 보이는 몸통 yaw (보간 2단)
        t = f / float(FPS)
        return angle * (1 - (k * math.exp(-s * t) - s * math.exp(-k * t)) / (k - s))
    def speed(f):  # 0~1 정규화 회전 속도
        t = f / float(FPS)
        return (math.exp(-s * t) - math.exp(-k * t)) / peak * (1 - ease(clamp01((f - (frames - TURN_SETTLE)) / float(TURN_SETTLE))))
    def twist(f): return sg * 9 * speed(f)  # 상체가 회전 방향으로 앞서감
    # 팔: 상체 월드 Yaw를 스프링으로 따라감 → 회전 중 뒤처지고 멈출 때 지나쳤다 돌아옴
    sub_n, dt = 8, 1.0 / (FPS * 8)
    w, z = 2 * math.pi * 1.7, 0.5
    pos, vel, swing = 0.0, 0.0, []
    for f in range(frames + 1):
        fade = 1 - ease(clamp01((f - (frames - 9)) / 9.0))
        swing.append((pos - root(f) - twist(f)) * fade)
        for i in range(sub_n):
            x = f + (i + 1) / float(sub_n)
            target = root(x) + twist(x)
            vel += (w * w * (target - pos) - 2 * z * w * vel) * dt
            pos += vel * dt
    return root, speed, twist, swing
def turn_fn(angle, frames):
    root, speed, twist, swing = turn_curves(angle, frames)
    sg = 1 if angle > 0 else -1
    def at(f):
        v = speed(f)
        c = dict(IDLE)
        stop = math.sin(math.pi * clamp01((f - (frames - TURN_SETTLE - 5)) / (TURN_SETTLE + 5.0))) ** 2  # 멈출 때 반동
        c['torso'] = add(IDLE['torso'], [9 * v + 3 * stop, twist(f), sg * (-8 * v + 3 * stop)])
        c['head'] = add(IDLE['head'], [-3 * v, 0])
        c['clav_r'] = add(IDLE['clav_r'], [4 * v, 0])
        c['clav_l'] = add(IDLE['clav_l'], [4 * v, 0])
        c['hand_r'] = add(IDLE['hand_r'], [-4 * v, -2 * v, (5 if sg < 0 else 1) * v])  # 바깥쪽 팔이 더 들림
        c['hand_l'] = add(IDLE['hand_l'], [4 * v, -2 * v, (5 if sg > 0 else 1) * v])
        c['swing'] = [swing[f]]
        return c
    return at, root
def build_turns():
    for k, (angle, frames) in TURNS.items():
        at, _ = turn_fn(angle, frames)
        s = make_seq('AS_Boss_Turn_' + k, frames, at)
        s.set_editor_property('enable_root_motion', False)
        unreal.EditorAssetLibrary.save_loaded_asset(s)
    # 재생은 ABP_Boss_Temp의 스테이트머신이 bTurnLeft/bTurnRight로 처리

# ---------- 에셋 기록 ----------
def make_seq(name, frames, fn, folder=OUT_DIR):
    path = folder + '/' + name
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        seq = unreal.load_asset(path)
    else:
        fac = unreal.AnimSequenceFactory(); fac.set_editor_property('target_skeleton', skel)
        seq = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.AnimSequence, fac)
    tracks = {}
    for f in range(frames + 1):
        for n, q in solve(fn(f)).items():
            tr = tracks.setdefault(n, [])
            if tr and dot(tr[-1], q) < 0: q = mul(q, -1)
            tr.append(q)
    ctl = seq.get_editor_property('controller')
    ctl.open_bracket(name)
    ctl.remove_all_bone_tracks()
    ctl.set_frame_rate(unreal.FrameRate(FPS, 1)); ctl.set_number_of_frames(unreal.FrameNumber(frames))
    for n, qs in tracks.items():
        ctl.add_bone_curve(n)
        if not ctl.set_bone_track_keys(n, [unreal.Vector(*LT[n])] * len(qs), [unreal.Quat(*q) for q in qs], [unreal.Vector(1, 1, 1)] * len(qs)):
            print('KEY FAIL', name, n)
    ctl.close_bracket()
    print(name, 'saved', unreal.EditorAssetLibrary.save_loaded_asset(seq), round(seq.get_play_length(), 2))
    return seq

def ao_name(y, p): return 'AS_Boss_AO_Y%s_P%s' % (('%+d' % y).replace('+', 'p').replace('-', 'm'), ('%+d' % p).replace('+', 'p').replace('-', 'm'))

def build_all():
    idle = make_seq('AS_Boss_Idle', IDLE_FRAMES, idle_at)
    make_seq('AS_Boss_GroundSlam_R', SLAM_FRAMES, slam_at)
    for y in AO_YAWS:
        for p in AO_PITCHES:
            s = make_seq(ao_name(y, p), 1, lambda f, c=aim_pose(y, p): c, OUT_DIR + '/AimOffset')
            s.set_editor_property('additive_anim_type', unreal.AdditiveAnimationType.AAT_ROTATION_OFFSET_MESH_SPACE)
            s.set_editor_property('ref_pose_type', unreal.AdditiveBasePoseType.ABPT_ANIM_FRAME)
            s.set_editor_property('ref_pose_seq', idle)
            s.set_editor_property('ref_frame_index', 0)
            unreal.EditorAssetLibrary.save_loaded_asset(s)

def report(seq, frames):  # 손 관절의 바닥 대비 최저 높이
    for f in frames:
        ps = APE.get_anim_pose_at_frame(seq, f, unreal.AnimPoseEvaluationOptions())
        out = []
        for s in 'rl':
            out.append(min((round(APE.get_bone_pose(ps, n, unreal.AnimPoseSpaces.WORLD).translation.z - 93.1, 1), n) for n in RL if n.endswith('_' + s) and n[:4] in ('hand', 'inde', 'midd', 'ring', 'pink', 'thum')))
        print(f, out)

def build_aim_offset():
    path = OUT_DIR + '/AO_Boss_Aim'
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        ao = unreal.load_asset(path)
    else:
        fac = unreal.AimOffsetBlendSpaceFactoryNew(); fac.set_editor_property('target_skeleton', skel)
        ao = unreal.AssetToolsHelpers.get_asset_tools().create_asset('AO_Boss_Aim', OUT_DIR, unreal.AimOffsetBlendSpace, fac)
    params = ao.get_editor_property('blend_parameters')
    for i, (n, lo, hi, g) in enumerate((('Yaw', -60, 60, 2), ('Pitch', -60, 30, 3))):
        b = unreal.BlendParameter()
        b.import_text('(DisplayName="%s",Min=%f,Max=%f,GridNum=%d,bSnapToGrid=True,bWrapInput=False)' % (n, lo, hi, g))
        params[i] = b
    ao.set_editor_property('blend_parameters', params)
    samples = []
    for y in AO_YAWS:
        for p in AO_PITCHES:
            a = '%s/AimOffset/%s' % (OUT_DIR, ao_name(y, p))
            s = unreal.BlendSample()
            s.import_text('(Animation="%s.%s",SampleValue=(X=%f,Y=%f,Z=0),RateScale=1.0)' % (a, ao_name(y, p), y, p))
            samples.append(s)
    ao.set_editor_property('sample_data', samples)
    # 축 스무딩(타깃 교체/상실 시 자세 튐 방지)
    ip = list(ao.get_editor_property('interpolation_param'))
    for i in (0, 1): ip[i].set_editor_property('interpolation_time', 0.2)
    ao.set_editor_property('interpolation_param', ip)
    ao.set_editor_property('preview_base_pose', unreal.load_asset(OUT_DIR + '/AS_Boss_Idle'))
    # 주의: Python으로 샘플을 넣으면 삼각분할(BlendSpaceData)이 만들어지지 않아 ABP에서 AO가 적용되지 않음.
    # 실행 후 MCP edit_blend_space(edit=rebuild) 또는 에셋 에디터에서 열어 저장할 것
    print('AO saved', unreal.EditorAssetLibrary.save_loaded_asset(ao))
    for b in list(ao.get_editor_property('blend_parameters'))[:2]: print(b.export_text())
    for s in ao.get_editor_property('sample_data'): print(s.export_text())
    return ao

HIT_WINDOW = (33, 39)  # 히트 판정 구간(프레임)
def build_montage():
    path = OUT_DIR + '/AM_Boss_GroundSlam_R'
    src = unreal.load_asset(OUT_DIR + '/AS_Boss_GroundSlam_R')
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        m = unreal.load_asset(path)
    else:
        fac = unreal.AnimMontageFactory()
        fac.set_editor_property('target_skeleton', skel); fac.set_editor_property('source_animation', src)
        m = unreal.AssetToolsHelpers.get_asset_tools().create_asset('AM_Boss_GroundSlam_R', OUT_DIR, unreal.AnimMontage, fac)
    AL = unreal.AnimationLibrary
    tracks = [str(t) for t in AL.get_animation_notify_track_names(m)]
    if 'Hit' not in tracks: AL.add_animation_notify_track(m, 'Hit')
    AL.remove_animation_notify_events_by_track(m, 'Hit')
    AL.add_animation_notify_state_event(m, 'Hit', HIT_WINDOW[0] / float(FPS), (HIT_WINDOW[1] - HIT_WINDOW[0]) / float(FPS), unreal.LSAnimNotifyState_AIActionHit)
    print('montage saved', unreal.EditorAssetLibrary.save_loaded_asset(m), m.get_play_length())
    return m

# ---------- 미리보기 (트랜지언트 임시 액터, 라벨 TMP_BossSlam_*) ----------
def clear_preview():
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    n = 0
    for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.SkeletalMeshActor):
        if a.get_actor_label().startswith('TMP_BossSlam_'):
            a.destroy_actor(); n += 1
    left = [a for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.SkeletalMeshActor) if a.get_actor_label().startswith('TMP_BossSlam_')]
    print('preview removed', n, 'left', len(left))

def preview(seq, frames, origin=(-3000, -2600), scale=3.0, step=330):
    clear_preview()
    sub_ = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    mesh = unreal.load_asset(SKEL.replace('_Skeleton', ''))
    for row, yaw in ((0, 0), (1, -90)):  # 0행 정면, 1행 측면
        for i, f in enumerate(frames):
            a = sub_.spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(origin[0] + i * step, origin[1] + row * 1800, -93 * scale), unreal.Rotator(roll=0, pitch=0, yaw=yaw), True)
            a.set_actor_label('TMP_BossSlam_%d_%d' % (row, f))
            a.set_actor_scale3d(unreal.Vector(scale, scale, scale))
            c = a.skeletal_mesh_component
            c.set_skinned_asset_and_update(mesh)
            c.set_update_animation_in_editor(True)
            c.override_animation_data(seq, False, False, f / float(FPS), 1.0)


def preview_aim(points, origin=(-3000, -2600), scale=3.0, step=330):
    clear_preview()
    sub_ = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    mesh = unreal.load_asset(SKEL.replace('_Skeleton', '')); ao = unreal.load_asset(OUT_DIR + '/AO_Boss_Aim')
    for row, yaw in ((0, 0), (1, -90)):
        for i, (y, p) in enumerate(points):
            a = sub_.spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(origin[0] + i * step, origin[1] + row * 1800, -93 * scale), unreal.Rotator(roll=0, pitch=0, yaw=yaw), True)
            a.set_actor_label('TMP_BossSlam_aim_%d_%d' % (row, i)); a.set_actor_scale3d(unreal.Vector(scale, scale, scale))
            c = a.skeletal_mesh_component
            c.set_skinned_asset_and_update(mesh); c.set_update_animation_in_editor(True)
            c.override_animation_data(ao, True, True, 0.0, 1.0)
            c.get_anim_instance().set_blend_space_position(unreal.Vector(y, p, 0))
