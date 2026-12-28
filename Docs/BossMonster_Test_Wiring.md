# BossMonster_Test 연결 표

아래 1~5번 연결은 두 트리에 모두 적용돼 있습니다 (2026-12-28). 이 표는 확인과 수정용이며, 같은 내용이 `Docs/StateTree/*.json`에 있습니다. 직접 연결한 전역 설정과 Reposition 조건은 JSON에 없습니다. 플레이 테스트는 아직 하지 않았습니다.

- 작업 폴더: `/Game/AI/BossMonster_Test`
- 전투 트리: `StateTree/ST_BossTest_Combat`
- 기본 트리: `StateTree/ST_BossTest_Base` (`ST_EnemyBaseTree` 복사본)
- 표의 `CGT`는 LS Combat Global Task, `BC`는 LS Boss Context입니다.
- 두 트리의 스키마는 Context Actor Class = `LSEnemyBase`, AI Controller Class = `LSAIController`로 같아야 합니다. 다르면 `SubtreeOverrides`가 전부 거부돼 보스가 등장 연출부터 멈춥니다.

## 1. ST_BossTest_Base (1곳)

| 상태 | 추가할 Task | 값 |
|---|---|---|
| PhaseChange | LS Status Tag | StatusTag = `State.Invincible` |

기존 `LS Run AI Action`은 그대로 두고 옆에 추가합니다. 포효 중에만 무적이 됩니다.

## 2. ST_BossTest_Combat 전역 설정

### 파라미터 (트리 Parameters)

| 이름 | 타입 |
|---|---|
| MoveLocation | Vector |
| JumpLocation | Vector |

### Global Tasks (순서 중요: CGT가 위)

| 순서 | Task | 값 | 바인딩 |
|---|---|---|---|
| 1 | LS Combat Global Task | - | - |
| 2 | LS Boss Context | RepositionAfterActions = `AI.Action.Attack.Skill`, 나머지 기본값 | TargetActor ← CGT.TargetActor |

## 3. Reposition (위치 이동)

| 상태 | Enter Condition |
|---|---|
| Reposition | Bool Compare: Left ← BC.bNeedReposition, Right = true |

| 상태 | Task | 값 | 바인딩 |
|---|---|---|---|
| PreMoveDelay | Delay Task | Duration 0.45, Random Deviation 0.15 | - |
| FindPosition | Run Env Query | Query Template = `EQS_BossTest_ShootPosition`, Run Mode = Single Best Item | Result ← 파라미터 MoveLocation |
| MoveToPosition | Move To | Acceptable Radius 80, Allow Strafe 켬, Track Moving Goal 끔 | Destination ← 파라미터 MoveLocation |
| MoveToPosition | LS Set Move Speed | MoveSpeed 400, Restore On Exit 켬 | - |
| Settle | Delay Task | Duration 0.4, Random Deviation 0.1 | - |

## 4. Decide (패턴 선택)

`Decide`의 Selection Behavior는 `Random Weighted By Utility`로 설정돼 있습니다.

### 점수와 가중치

`WaitIdle`을 뺀 모든 상태에 `LS Action Score`를 하나씩 넣습니다. 공통 바인딩은 TargetActor ← CGT.TargetActor, LastActionTag ← BC.LastActionTag입니다.

| 상태 | Weight | ActionTag | IdealMin | IdealMax | Falloff | Repeat |
|---|---|---|---|---|---|---|
| BurstFire | 1.0 | `AI.Action.Attack.Ranged` | 800 | 2000 | 800 | 0.5 |
| Melee | 2.0 | `AI.Action.Attack.Melee` | 0 | 450 | 50 | 0.25 |
| KnockBack | 1.5 | `AI.Action.Attack.KnockBack` | 0 | 600 | 100 | 0 |
| Missile | 0.8 | `AI.Action.Attack.Skill` | 1200 | 3000 | 500 | 0 |
| JumpSlam | 0.8 | `AI.Action.Attack.JumpSlam` | 1000 | 2500 | 200 | 0 |
| WaitIdle | 1.0 | Constant 0.05를 사용 | - | - | - | - |

`WaitIdle`의 Constant는 꼭 필요합니다. 모든 점수가 0이면 선택이 실패합니다.

### Enter Condition

| 상태 | 조건 |
|---|---|
| JumpSlam | Integer Compare: Left ← CGT.CurrentPhase, `>=`, Right = 1 |

### Task

`LS Run AI Action`과 `LS Face Target`의 TargetActor는 모두 CGT.TargetActor에 바인딩합니다.

| 상태 | Task 1 | Task 2 |
|---|---|---|
| BurstFire | LS Run AI Action: `AI.Action.Attack.Ranged` | Delay Task: 2.5, 편차 0.5 |
| Melee | LS Run AI Action: `AI.Action.Attack.Melee` | LS Face Target: Track 1.2, Speed 120 |
| KnockBack | LS Run AI Action: `AI.Action.Attack.KnockBack` | LS Face Target: Track 0.6, Speed 120 |
| Missile | LS Run AI Action: `AI.Action.Attack.Skill` | LS Face Target: Track 1.0, Speed 90 |
| WaitIdle | Delay Task: 0.5, 편차 0.1 | - |

`BurstFire`의 Tasks Completion은 `Any`(기본값)여야 합니다. 사격 액션은 스스로 끝나지 않아 Delay가 끝낼 때 함께 중단됩니다.

### JumpSlam 하위 상태

| 상태 | Task | 값 | 바인딩 |
|---|---|---|---|
| JumpFindLanding | Run Env Query | Query Template = `EQS_BossTest_JumpLanding`, Single Best Item | Result ← 파라미터 JumpLocation |
| JumpLeap | LS Jump To Location | ArcParam 0.5, MaxDuration 3 | TargetLocation ← 파라미터 JumpLocation |
| JumpSlamHit | LS Run AI Action | `AI.Action.Attack.JumpSlam` | TargetActor ← CGT.TargetActor |
| JumpSlamHit | LS Face Target | Track 0.5, Speed 120 | TargetActor ← CGT.TargetActor |

## 5. Recover (패턴 후 딜레이)

| 상태 | Enter Condition | Delay Task |
|---|---|---|
| RecoverLight_P2 | Integer Compare: CGT.CurrentPhase `>=` 1 | 0.7, 편차 0.15 |
| RecoverLight_P1 | 없음 | 0.9, 편차 0.2 |
| RecoverHeavy_P2 | Integer Compare: CGT.CurrentPhase `>=` 1 | 1.1, 편차 0.2 |
| RecoverHeavy_P1 | 없음 | 1.5, 편차 0.3 |

P2가 P1보다 위에 있어야 합니다. 현재 순서가 맞습니다.

## 6. 만들어 둔 전이 (추가 작업 없음)

| 출발 | 조건 | 도착 |
|---|---|---|
| PreMoveDelay | 완료 | FindPosition |
| FindPosition | 성공 / 실패 | MoveToPosition / Decide |
| MoveToPosition | 완료 | Settle |
| Settle | 완료 | Decide |
| BurstFire, KnockBack | 완료 | RecoverLight |
| Melee, Missile | 완료 | RecoverHeavy |
| JumpFindLanding | 성공 / 실패 | JumpLeap / WaitIdle |
| JumpLeap | 성공 / 실패 | JumpSlamHit / RecoverLight |
| JumpSlamHit | 완료 | RecoverHeavy |
| WaitIdle, Recover 4개 | 완료 | Root |

Root로 돌아오면 이동이 필요한지 먼저 보고, 필요 없으면 다음 패턴을 고릅니다.

## 7. 액션 값

| 에셋 | 사거리 | 쿨다운 | 데미지 | 타격 구간(초) |
|---|---|---|---|---|
| BP_BossTest_Burst | 0~2500 | 1 | 발당 5, 간격 0.4초 | - |
| BP_BossTest_Melee | 0~500 | 4 | 20 (테이블) | 1.51~2.20 |
| BP_BossTest_KnockBack | 0~700 | 10 | 없음 (밀치기만) | 0.85~0.95 |
| BP_BossTest_Missile | 1200~5000 | 12 | 원본 설정 | - |
| BP_BossTest_JumpSlam | 0~2500 | 15 | 20 (테이블) | 0.87~1.10 |

사격은 매번 중단으로 끝나 쿨다운이 걸리지 않습니다. 연속 사용은 Repeat 값으로 조절합니다.

`BossMonster_Test` 행: 체력 3000, 공격력 20, 체력 50%에서 페이즈 1로 전환, 타깃은 Top Damage(교체 간격 8초).

## 8. 테스트할 때 볼 것

1. 레벨에 `BP_BossMonster_Test`를 배치하고 NavMesh가 있는지 확인합니다.
2. 패턴 사이에 딜레이가 보이는지, 이동 전에 잠깐 멈추는지 봅니다.
3. 가까이 붙으면 근접이나 넉백이 나오는지 봅니다.
4. 엄폐물 뒤로 숨으면 1초 이상 지난 뒤에 이동하는지 봅니다. 한 자리를 최소 3.5초 유지하므로 더 늦을 수 있습니다.
5. 체력 50%에서 바로 포효하고, 그동안 데미지를 받지 않는지 봅니다.
6. 페이즈 2에서 점프 착지 지점과 내려찍기 판정이 맞는지 봅니다. 판정은 왼손(`hand_l`) 기준 반경 250이고, 액션의 `bDrawDebug`를 켜면 보입니다.

## 9. 알려진 제한

- 타깃 교체는 8초 간격으로만 막습니다. 패턴 도중에 간격이 지나면 바라보는 대상이 바뀔 수 있습니다.
- 미사일 몽타주는 페이즈 전환과 같은 포효 동작입니다. `AM_BossTest_Missile`에서 바꾸면 됩니다.
- NavMesh 에이전트 반경은 35인데 보스 캡슐은 150입니다. 좁은 곳에서 끼일 수 있습니다.
- 그로기는 2차 작업으로 미뤄 두었습니다.
