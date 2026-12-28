# LastStand

언리얼 엔진 5(소스 빌드)와 C++로 만든 서버 권위 방식의 멀티플레이 3인칭 슈터입니다.

<!-- 대표 GIF -->

주요 구현

- [네트워크 전투](#1-네트워크-전투): 클라이언트 예측, 서버사이드 리와인드, CMC 이동 예측(달리기·대시·로프 액션)
- [보스 AI](#2-보스-ai): StateTree와 DataTable 기반의 서버 전용 AI
- [인벤토리 / 장비 시스템](#3-인벤토리--장비-시스템): 델타 복제 인벤토리, 장비 칸과 포커스 무기, 탄약 연동
- [UI 시스템](#4-ui-시스템): GameplayTag 레이어/슬롯, 이벤트 버스, 드래그 앤 드롭
- [절차적 던전 생성](#5-절차적-던전-생성): 방 서브레벨을 문 단위로 연결하는 플러그인

기술 스택: UE5, C++, Dedicated Server, StateTree, Enhanced Input, GameplayTags, Niagara, UMG

---

## 1. 네트워크 전투

### 발사 흐름

```mermaid
flowchart LR
    A[클라 예측 발사] --> B[ServerRPCFire]
    B --> C[서버 리와인드 판정]
    C --> D[Multicast 연출]
```

- 소유 클라이언트가 먼저 트레이스, 몽타주, 이펙트, 데미지 넘버를 처리하고 `ServerRPCFire(Start, End, HitActor)`를 보냅니다.
- 서버는 연사 간격(`Interval * 0.9`)과 탄약을 확인하고, 클라이언트가 알린 명중을 리와인드로 다시 판정한 뒤 데미지를 적용합니다.
- 연출은 `NetMulticast Unreliable`로 보내고, 이미 재생한 소유 클라이언트는 `IsLocallyControlled()`로 건너뜁니다.
- 히트스캔 전용 트레이스 채널을 사용합니다. 캡슐은 이 채널을 무시하고 부위별 히트박스(머리 2.0, 약점 3.0, 팔다리 0.7)만 맞습니다.

### 서버사이드 리와인드

- 서버 틱마다 히트박스의 위치, 회전, 크기를 기록해 200ms 동안 보관합니다. 최소 기록 간격은 20ms입니다.
- 되감는 시간은 서버가 측정한 쏜 사람의 핑(RTT)이며 최대 200ms입니다. 클라이언트가 보낸 시각은 사용하지 않습니다.
- 해당 시점 앞뒤 스냅샷을 `Lerp`/`Slerp`로 보간하고, 레이를 박스 로컬 공간으로 옮겨 OBB 교차를 검사합니다.
- 히트박스는 `ILSHitboxInterface`로 가져오므로 컴포넌트가 특정 캐릭터 클래스에 의존하지 않습니다.
- 부위 배율이 필요 없는 적은 `bUsePhysicsAsset`을 켜서 물리 에셋 바디로 판정합니다. 바디를 과거 포즈로 옮겨 `LineTraceComponent`를 실행한 뒤 원래 포즈로 되돌립니다.
- 데디 서버에서도 본 위치가 갱신되도록 `AlwaysTickPoseAndRefreshBones`를 사용합니다.
- 디버그 옵션을 켜면 발사 순간 클라이언트가 본 판정 형상과 서버가 되감은 형상을 다른 색으로 겹쳐 그립니다. 되감은 시간과 명중 결과도 함께 표시합니다.

```cpp
// 일부 생략
float RewindTime = Shooter->GetPlayerState()->GetPingInMilliseconds() * 0.001f;
const float QueryTime = Now - FMath::Clamp(RewindTime, 0.0f, HistoryEndOffset);

Alpha = (QueryTime - Before->Time) / (After->Time - Before->Time);
const FHitBoxSnapshot Box = InterpolateBox(Pair.Value, *BoxB, Alpha);
if (SegmentIntersectsBox(Box, TraceStart, TraceEnd)) { /* 히트박스 반환 */ }
```

### 이동 예측

- `UCharacterMovementComponent`를 상속해 달리기, 대시, 로프 액션의 이동을 CMC 예측 흐름 안에서 처리합니다.
- `FSavedMove_LS`에 입력을 저장하고 `FLAG_Custom_0~3` 압축 플래그(달리기/대시/로프 점프/스윙)로 서버에 보냅니다. 목표 위치나 앵커는 커스텀 `FCharacterNetworkMoveData`로 함께 보냅니다.
- 대시는 `FRootMotionSource_ConstantForce`를 사용해 서버 보정과 리플레이에 포함됩니다.
- 대시 중에는 서버가 `State.Invincible` 태그를 붙여 데미지를 막습니다. 루트모션 종료 시점은 클라이언트 이동 패킷에 영향을 받으므로 태그는 서버 타이머로 제거합니다.
- 대시나 로프 요청이 있는 move는 `CanCombineWith`에서 합치지 않습니다.
- 리플레이가 현재 프레임 입력을 덮어쓰지 않도록 `ClientUpdatePositionAfterServerUpdate` 전후로 입력을 보존합니다.

### 로프 액션

- 소유 클라이언트가 매 틱 시선 방향으로 구체 스윕을 합니다. 바닥에 맞으면 그 지점을, 벽에 맞으면 모서리 위를 착지 후보로 찾습니다.
- 캡슐이 설 공간이 있으면 착지 점프, 없고 앵커가 충분히 높으면 스윙입니다. 가능한 동작에 맞는 표시 위젯을 `UI.Slot.Rope` 슬롯에 넣습니다.
- 착지 점프는 커스텀 루트모션 소스 `FLSRootMotionSource_ParabolicMoveTo`(직선 보간 + 포물선)로 이동합니다. 매 틱 끝에 있어야 할 위치로 속도를 계산해 오차가 누적되지 않습니다.
- 서버는 자기 시점에서 착지점을 다시 찾아 점프를 확정합니다. 클라이언트 착지점과 비교해 거부하던 방식에서는 조준이 조금만 달라도 출발점으로 되돌아갔습니다.
- 목표가 다르면 `MatchesAndHasSameState`가 상태 불일치로 판단해 재시뮬레이션하고, `UpdateStateFrom`이 서버 궤적을 복사합니다. 같은 점프인지 식별하는 `Matches`에서는 목표를 비교하지 않습니다.
- 스윙은 커스텀 무브먼트 모드(`PhysSwing`)입니다. 중력, 방향키 가속, 로프 길이를 넘은 만큼의 장력, 로프 방향 감쇠를 적용하고 벽에 막히면 미끄러집니다.
- 로프 이펙트는 소유 클라이언트가 바로 재생하고 서버를 거쳐 다른 클라이언트에 전파합니다. 애님 인스턴스는 앵커 위치로 팔 IK와 몸 기울기를 계산합니다.

```cpp
// 일부 생략
bool FLSRootMotionSource_ParabolicMoveTo::MatchesAndHasSameState(const FRootMotionSource* Other) const
{
    // 궤적이 다르면 다른 상태 → 클라가 재시뮬레이션하며 서버 궤적을 받음
    const auto* OtherCast = static_cast<const FLSRootMotionSource_ParabolicMoveTo*>(Other);
    return FRootMotionSource::MatchesAndHasSameState(Other)
        && FVector::PointsAreNear(TargetLocation, OtherCast->TargetLocation, 1.0f)
        && FMath::IsNearlyEqual(ArcHeight, OtherCast->ArcHeight, 1.0f);
}
```

관련 코드
- 판정: [LSWeaponHitscan.cpp](Source/LastStand/Item/Equipment/Weapon/LSWeaponHitscan.cpp), [LSServerSideRewindComponent.cpp](Source/LastStand/Character/Components/LSServerSideRewindComponent.cpp), [LSHitboxComponent.cpp](Source/LastStand/Character/Components/LSHitboxComponent.cpp)
- 이동: [LSCharacterMovementComponent.cpp](Source/LastStand/Character/Components/LSCharacterMovementComponent.cpp), [LSRopeActionComponent.cpp](Source/LastStand/Character/Components/LSRopeActionComponent.cpp), [LSRootMotionSource.cpp](Source/LastStand/Character/Components/RootMotion/LSRootMotionSource.cpp)

---

## 2. 보스 AI

여러 플레이어가 함께 상대하는 보스입니다. 판단은 서버에서만 하고 클라이언트에는 결과만 복제합니다. 몬스터마다 다른 서브트리, 액션, 타깃 규칙, 페이즈는 `FEnemyData` 행에서 설정합니다.

<!-- 보스 교전 GIF -->

```mermaid
flowchart LR
    D[FEnemyData] -->|서브트리·액션·타깃 규칙·페이즈| P
    subgraph P[적 폰 - 서버]
        S[Perception / Stat] -->|AI.Event| H[EventHub]
        A[ActionComponent]
    end
    H --> T[StateTree<br/>Base + Linked Subtree]
    T -->|Task / Condition| A
    A -->|Multicast| V[클라 연출]
    P -->|복제 값| N[클라 애님 인스턴스]
```

### 계층과 책임

- 입력 (Perception, Stat, 페이즈): 게임 상태 변화를 `AI.Event` 태그 이벤트로 알립니다. StateTree를 직접 참조하지 않습니다.
- 이벤트 허브 (`ULSAIEventHubComponent`): StateTree로 이벤트를 보내는 유일한 통로입니다. 태그 검증과 StateTree 컴포넌트 탐색을 맡습니다.
- 판단 (StateTree): 상태 전이를 담당합니다. Global Task가 타깃과 페이즈를 바인딩 소스로 제공합니다.
- 실행 (`ULSAIActionComponent` + `ULSAIActionBase`): 활성화, 틱, 종료, 취소, 쿨다운, 사거리는 베이스가 처리하고 파생 클래스(근접 스윕, 히트스캔, 미사일, 넉백, 몽타주)는 동작만 구현합니다. `FEnemyData::Actions`(태그와 클래스 매핑)를 읽어 적마다 인스턴스를 만듭니다.

### 액션 생명주기

- 한 번에 하나의 액션만 실행합니다.
- 액션이 끝나면 `MakeWeakExecutionContext`로 Task를 완료합니다.
- 상태를 벗어나면 Task가 실행 중인 액션을 취소합니다. 취소된 액션은 쿨다운을 시작하지 않습니다.
- `LS Can Run AI Action` Condition으로 전이 전에 실행 가능 여부를 확인합니다. 전이하면서 현재 액션이 취소되는 경우에는 `bIgnoreCurrentAction`으로 대상 액션만 검사합니다.

```cpp
// 일부 생략
InstanceData.FinishedHandle = InstanceData.ActionComp->OnActionFinished.AddLambda(
    [WeakContext = Context.MakeWeakExecutionContext(), ActionTag = InstanceData.ActionTag](FGameplayTag FinishedTag, bool bSucceeded)
    {
        if (FinishedTag == ActionTag)
        {
            WeakContext.FinishTask(bSucceeded ? EStateTreeFinishTaskType::Succeeded : EStateTreeFinishTaskType::Failed);
        }
    });
```

### 서브트리 교체

- Base StateTree의 Linked Asset 상태에 `AI.Subtree.*` 태그를 지정하고, `FEnemyData::SubtreeOverrides`의 트리로 `SetLinkedStateTreeOverrides`를 호출합니다.
- 호출 순서는 `SetStateTree`, 오버라이드 적용, `StartLogic`입니다.

### 타깃 선정과 페이즈

- 서버에서만 동작하는 캡슐로 플레이어를 감지합니다.
- 선정 방식은 `Closest`, `TopDamage`, `Random`, `RandomLocked` 중 데이터로 고릅니다. `TopDamage`는 `ULSStatComponent`에 기록된 공격자별 누적 데미지를 사용합니다.
- `TargetChangeDelay` 동안은 타깃을 유지하고, 타깃이 사라지거나 범위를 벗어나면 바로 다시 선정합니다.
- 처음 감지하면 감지 범위를 넓히고 `Initialization` 이벤트를, 타깃이 바뀌면 `TargetChange` 이벤트를 보냅니다. 일정 시간 아무도 없으면 범위를 되돌리고 `Idle` 이벤트를 보냅니다.
- 페이즈는 체력 비율 임계치로 전환합니다. 한 번에 여러 임계치를 넘으면 가장 낮은 것만 발동합니다. 현재 페이즈는 `CurrentPhase`로 복제하고 이벤트 페이로드에도 담습니다.

### StateTree 노드

| 노드 | 기능 |
|---|---|
| `LS Action Score` | 쿨다운과 사거리에 걸리는 액션은 0점, 나머지는 적정 거리와 직전 사용 여부로 점수 계산 |
| `LS Boss Context` | 타깃과의 거리, 시야, 한 위치에 머문 시간을 계산해 이동 필요 여부 출력 |
| `LS Face Target` | 정해진 시간 동안 일정 속도로 타깃을 향해 회전하고 이후 방향 고정 |
| `LS Status Tag` | 상태가 켜져 있는 동안 스탯 컴포넌트에 태그 부여 (예: 무적) |
| `LS Random Interval Event` | 랜덤 간격으로 이벤트 허브에 이벤트 전송 |
| `LS Set Move Speed` | 상태에 머무는 동안 최대 이동 속도 변경 |
| `LS Jump To Location` | `LaunchCharacter`로 지정 위치까지 포물선 점프, 착지하면 완료 |

EQS 컨텍스트 `LS Target`은 퍼셉션 컴포넌트가 고른 타깃을 쿼리 기준점으로 넘깁니다.

### 클라이언트 표현

- AI 컨트롤러는 서버에만 있으므로 컨트롤 회전, 턴 플래그, 페이즈, 원거리 공격 여부를 복제하고 클라이언트 애님 인스턴스가 이를 사용합니다.
- 애님 인스턴스는 복제된 컨트롤 회전으로 에임 오프셋과 스트레이프 방향을 계산합니다.
- 몸 방향은 `RInterpTo`로 컨트롤 방향을 따라가고, 차이가 60도 이상이면 서버가 턴 플래그를 설정합니다. 몽타주 재생 중에는 회전하지 않습니다.
- 히트스캔 액션의 조준점은 타깃을 지연 추적합니다. 지수 보간을 사용해 서버 프레임레이트가 달라도 지연 시간이 비슷하고, 컨트롤 회전도 같은 조준점을 향해 총구와 탄도가 맞습니다.

관련 코드
- 이벤트: [LSAIEventHubComponent.cpp](Source/LastStand/AI/Components/LSAIEventHubComponent.cpp), [LSAIPerceptionComponent.cpp](Source/LastStand/AI/Components/LSAIPerceptionComponent.cpp)
- 판단: [LSAIController.cpp](Source/LastStand/AI/LSAIController.cpp), [LSStateTreeRunAIActionTask.cpp](Source/LastStand/AI/StateTree/LSStateTreeRunAIActionTask.cpp), [LSStateTreeActionScoreConsideration.cpp](Source/LastStand/AI/StateTree/LSStateTreeActionScoreConsideration.cpp), [LSStateTreeBossContextTask.cpp](Source/LastStand/AI/StateTree/LSStateTreeBossContextTask.cpp), [StateTree 폴더](Source/LastStand/AI/StateTree)
- 실행: [LSAIActionComponent.cpp](Source/LastStand/AI/Components/LSAIActionComponent.cpp), [LSAIActionBase.cpp](Source/LastStand/AI/Action/LSAIActionBase.cpp), [LSAIAction_Hitscan.cpp](Source/LastStand/AI/Action/LSAIAction_Hitscan.cpp)
- 데이터·표현: [LSEnemyData.h](Source/LastStand/DataTable/LSEnemyData.h), [LSEnemyBase.cpp](Source/LastStand/AI/LSEnemyBase.cpp), [LSAIAnimInstance.cpp](Source/LastStand/Animation/LSAIAnimInstance.cpp)

---

## 3. 인벤토리 / 장비 시스템

줍기, 버리기, 장착, 해제, 재장전은 모두 서버에서 처리합니다. 클라이언트는 요청만 보내고 복제된 결과로 화면을 갱신합니다.

<!-- 인벤토리 / 장비 GIF -->

```mermaid
flowchart LR
    W[드롭 아이템] -->|줍기| I[인벤토리]
    I -->|버리기| W
    I -->|장착| E[장비 칸]
    E -->|해제 + 남은 탄약| I
    I -->|수량 변경 델리게이트| C[탄약 캐시]
    C -->|재장전 가능 수량| E
```

### 아이템 데이터

- 인벤토리 항목은 `ItemID`와 수량만 갖습니다. 아이콘, 드롭 액터, 무기 클래스, 부착 소켓은 `FItemData`와 `FWeaponData` 테이블에서 같은 ID로 찾습니다.
- 발사 간격, 최대 탄약, 몽타주, 애님 레이어처럼 무기마다 다른 값은 `ULSWeaponInfoData` 데이터 에셋에 둡니다.

### 인벤토리

- `FFastArraySerializer`를 사용해 바뀐 항목만 복제합니다. 같은 아이템은 수량을 합치고, 수량이 0 이하가 되면 항목을 제거합니다.
- 델리게이트는 두 가지입니다. `OnInventoryUpdated`는 UI 갱신용이고, `OnInventoryItemChanged(ItemID, Delta)`는 서버에서 수량이 변할 때 탄약 캐시 같은 게임플레이 코드에 알립니다.

### 줍기와 버리기

- 드롭 아이템의 오버랩을 서버가 감지해 줍기 후보 목록을 관리하고 클라이언트에 복제합니다.
- 상호작용 키는 가장 가까운 후보를 줍습니다. UI에서 고를 때는 서버가 발급한 `InstanceID`(GUID)를 보내고, 서버는 후보 목록에 있는 아이템만 처리합니다.
- 버리기 요청은 서버가 보유 수량을 확인합니다. 화면이 복제보다 늦어 같은 아이템을 두 번 버리거나 실제보다 많은 수량을 보내면 거부합니다.
- 드롭 액터는 `SpawnActorDeferred`로 만들어 `BeginPlay` 전에 이름과 수량을 넣습니다.

```cpp
// ServerRPCDropItemToWorld 일부
const int32 OwnedQuantity = GetItemQuantity(ItemID);
if (Quantity <= 0 || Quantity > OwnedQuantity)
{
    return;
}
```

### 장착과 해제

- 장비 칸은 Main, Sub, Throwable, Melee 네 가지이고 칸마다 하나씩 장착합니다.
- 서버는 무기 보유 여부와 부착 소켓을 확인한 뒤 무기를 지연 스폰해 소켓에 붙입니다. 같은 칸에 무기가 있으면 인벤토리로 돌려보내고, 새 무기를 인벤토리에서 차감합니다.
- `TMap`은 복제되지 않으므로 장비 액터 배열을 복제하고, 클라이언트는 `OnRepEquipments`에서 칸별 맵을 다시 만듭니다.
- 여러 무기를 장착해도 손에 드는 것은 `FocusEquipment` 하나입니다. 나머지는 숨기고 틱과 충돌을 끕니다.
- 무기 교체는 `Action.Player.SwapWeapon` 규칙으로 막을 수 있습니다. 장착 직후에는 `EquipIntervalTime` 동안 장착 상태로 표시해 발사와 장전 규칙에 사용합니다.

### 포커스 무기 전환

- `OnRepFocusEquipment`에서 이전 무기의 애님 레이어를 해제하고 새 무기의 레이어를 연결합니다.
- 무기의 `bIsActived`가 복제되면 장착 몽타주를 재생하고, 집어넣을 때는 같은 몽타주를 역재생합니다.
- 소유 클라이언트는 무기 데이터에 지정된 조준선과 무기 정보 위젯을 HUD 슬롯에 넣고, 해제할 때 제거합니다.
- 해제한 무기는 서버에서 파괴하고 각 머신이 `EndPlay`에서 정리합니다. 애님 레이어와 스프링암은 무기들이 공유하므로, 활성 상태였던 무기만 정리해 현재 무기에 영향을 주지 않습니다.

### 탄약

- 예비 탄약은 인벤토리의 탄약 아이템입니다. 장비 컴포넌트가 `OnInventoryItemChanged`를 받아 탄약만 따로 캐시하고 복제합니다. 무기와 HUD는 이 캐시에서 수량을 읽습니다.
- 재장전은 서버 타이머가 끝날 때 부족한 탄약과 보유량 중 작은 값만큼 채우고 인벤토리에서 차감합니다. 도중에 취소하면 탄약은 줄지 않습니다.
- 무기를 해제하면 탄창에 남은 탄약을 인벤토리로 돌려줍니다.

```cpp
// FinishReload 일부
const int32 Needed = static_cast<int32>(MaxAmmo) - static_cast<int32>(CurrentAmmo);
const int32 ReloadAmount = FMath::Min(Needed, GetReserveAmmo());

CurrentAmmo += static_cast<uint32>(ReloadAmount);
IC->AddDeltaToItem(AmmoName, -ReloadAmount);   // 델리게이트로 탄약 캐시와 HUD 갱신
```

관련 코드
- 인벤토리: [LSItemArray.h](Source/LastStand/Item/LSItemArray.h), [LSInventoryComponent.cpp](Source/LastStand/Character/Components/LSInventoryComponent.cpp)
- 줍기: [LSInteractionComponent.cpp](Source/LastStand/Character/Components/LSInteractionComponent.cpp), [LSDropItem.cpp](Source/LastStand/Props/LSDropItem.cpp)
- 장비: [LSEquipmentComponent.cpp](Source/LastStand/Character/Components/LSEquipmentComponent.cpp), [LSWeaponBase.cpp](Source/LastStand/Item/Equipment/Weapon/LSWeaponBase.cpp), [LSWeaponHitscan.cpp](Source/LastStand/Item/Equipment/Weapon/LSWeaponHitscan.cpp)
- 데이터: [LSItemData.h](Source/LastStand/DataTable/LSItemData.h), [LSWeaponData.h](Source/LastStand/DataTable/LSWeaponData.h), [LSWeaponInfoData.h](Source/LastStand/Data/LSWeaponInfoData.h)

---

## 4. UI 시스템

게임플레이 코드는 GameplayTag로 위치를 지정하거나 이벤트를 보내고, 위젯 생성과 입력 모드 전환은 UI 서브시스템이 맡습니다.

<!-- UI GIF -->

```mermaid
flowchart LR
    PC[PlayerController] -->|루트 레이아웃 생성| U[ULSUISubsystem]
    GM[GameModeInfo] -->|레이어에 위젯 추가| U
    W[무기 / 상호작용 / 로프] -->|슬롯에 위젯 주입| U
    C[Stat / Equipment / Weapon] -->|Broadcast| E[ULSUIEventSubsystem]
    E -->|구독| H[HUD 위젯]
```

### 레이어와 입력 모드

- 루트 레이아웃이 Game / Menu / Modal 레이어를 `UI.Game`, `UI.Menu`, `UI.Modal` 태그로 서브시스템에 등록합니다.
- 레이어에 올릴 위젯은 게임 모드 데이터 에셋(`ULSGameModeInfoData`)에 소프트 클래스로 지정합니다. `ULSGameModeInfoComponent`가 이 데이터를 복제받아 클라이언트에서 위젯을 만듭니다.
- 레이어는 열린 위젯의 스택을 관리하고, 스택이 비면 꺼집니다.
- 레이어가 켜지거나 꺼지면 Menu, Modal, Game 순으로 켜진 레이어를 찾아 그 레이어의 입력 모드(Game / GameAndUI / UIOnly)를 적용합니다. 메뉴를 닫으면 게임 입력으로 돌아옵니다.
- 데디 서버에서는 `ShouldCreateSubsystem`에서 UI 서브시스템을 만들지 않습니다.

### 슬롯 주입

- 조준선, 무기 정보, 주변 아이템, 로프 표시처럼 내용이 바뀌는 자리는 `ULSSlotWidget`에 `UI.Slot.*` 태그를 붙이고 바깥에서 위젯 클래스를 넘겨 채웁니다.
- 위젯을 넣으면 `FSlotHandle`을 받고, 이 핸들로 제거합니다. 무기를 추가해도 HUD 블루프린트는 고치지 않습니다.
- 슬롯보다 먼저 들어온 요청은 `PendingInjections`에 두었다가 슬롯이 등록될 때 채웁니다. 폰과 HUD의 생성 순서에 영향을 받지 않습니다.

```cpp
void ULSUISubsystem::RegisterSlot(FGameplayTag SlotTag, ULSSlotWidget* SlotWidget)
{
    SlotWidgetMap.FindOrAdd(SlotTag).Add(SlotWidget);

    // 슬롯보다 먼저 들어온 주입 요청 처리
    if (TArray<FSlotEntry>* Pending = PendingInjections.Find(SlotTag))
    {
        for (const FSlotEntry& Entry : *Pending)
        {
            SlotWidget->AddWidget(Entry.WidgetClass, Entry.HandleId);
        }
        PendingInjections.Remove(SlotTag);
    }
}
```

### 이벤트 버스

- `ULSUIEventSubsystem`은 체력, 탄약, 예비 탄약, 장비, 포커스 무기, 데미지, 인벤토리 입력 델리게이트를 갖습니다. 컴포넌트가 브로드캐스트하고 위젯이 구독합니다.
- 체력, 탄약, 장비 이벤트는 로컬에서 조종하는 플레이어 폰일 때만 보냅니다. 적이나 다른 플레이어의 값은 내 HUD에 반영되지 않습니다.
- 예비 탄약은 변경 신호만 보내고, 위젯이 장비 컴포넌트에서 현재 포커스 무기의 수량을 읽습니다. 위젯이 복제보다 늦게 만들어질 수 있어 `NativeConstruct`에서도 한 번 읽습니다.

### 드래그 앤 드롭

- 인벤토리, 주변 아이템, 장비 칸 사이의 이동은 아이템/장비 두 가지 `UDragDropOperation`으로 처리합니다. 놓은 칸과 오퍼레이션 종류에 따라 줍기, 버리기, 장착, 해제 RPC를 보냅니다.
- 우클릭은 같은 동작을 바로 실행합니다. 인벤토리에서는 장착, 주변 목록에서는 줍기, 장비 칸에서는 해제입니다.
- 목록은 복제된 데이터가 바뀔 때 다시 그립니다. 드래그 중이던 위젯이 사라지므로 진행 중인 드래그는 취소합니다.

### 월드 체력바와 데미지 넘버

- 적 체력바는 적이 `GetUserWidgetObject()`로 위젯을 꺼내 스탯 컴포넌트를 넘겨 초기화합니다. 체력이 가득 차 있을 때는 숨깁니다.
- 데미지 넘버는 정해진 개수를 미리 만들어 재사용합니다. 쉬는 위젯이 없으면 가장 먼저 쓴 것부터 다시 씁니다.

관련 코드
- 구조: [LSUISubsystem.cpp](Source/LastStand/UI/LSUISubsystem.cpp), [LSLayerWidget.cpp](Source/LastStand/UI/LSLayerWidget.cpp), [LSSlotWidget.cpp](Source/LastStand/UI/LSSlotWidget.cpp), [LSGameModeInfoComponent.cpp](Source/LastStand/GameState/Components/LSGameModeInfoComponent.cpp)
- 이벤트: [LSUIEventSubsystem.h](Source/LastStand/UI/LSUIEventSubsystem.h), [LSPlayerFocusEquipmentWidget.cpp](Source/LastStand/UI/Widget/LSPlayerFocusEquipmentWidget.cpp)
- 위젯: [LSInventorySlotWidget.cpp](Source/LastStand/UI/Widget/LSInventorySlotWidget.cpp), [LSInventoryEntryWidget.cpp](Source/LastStand/UI/Widget/LSInventoryEntryWidget.cpp), [LSEquipmentSlotWidget.cpp](Source/LastStand/UI/Widget/LSEquipmentSlotWidget.cpp), [LSDamageLayerWidget.cpp](Source/LastStand/UI/Widget/LSDamageLayerWidget.cpp), [LSEnemyStatWidget.cpp](Source/LastStand/UI/Widget/LSEnemyStatWidget.cpp)

---

## 5. 절차적 던전 생성

방 서브레벨의 문을 맞춰 이어 붙이는 플러그인입니다. Runtime 모듈(`MapGenerator`)과 Editor 모듈(`MapGeneratorEditor`)로 나눴습니다.

<!-- 던전 생성 GIF -->

- 백트래킹 DFS로 메인 경로를 만들고, 남은 문에 `SideRoomDepth`만큼 곁방을 붙입니다.
- 방 경계 박스를 월드 AABB로 변환해 기존 방과 겹치는지 검사하고, `ULevelStreamingDynamic`으로 방마다 스트리밍합니다.
- 같은 시드에서는 결과가 같으므로 서버가 정한 시드만 복제하고 각 머신이 직접 생성합니다. 방 인스턴스 이름은 배치 인덱스로 고정해 머신 간에 맞춥니다.
- 방 레벨에 경계와 문 볼륨을 배치하고, DataTable 우클릭 메뉴로 그 정보를 행에 export합니다.

관련 코드: [MapGeneratorSubsystem.cpp](Plugins/MapGenerator/Source/MapGenerator/Private/MapGeneratorSubsystem.cpp), [MapGeneratorActor.cpp](Plugins/MapGenerator/Source/MapGenerator/Private/MapGeneratorActor.cpp), [MapGeneratorEditor.cpp](Plugins/MapGenerator/Source/MapGeneratorEditor/Private/MapGeneratorEditor.cpp)

---

## 기타 구현

- 액션 상태: 대시, 로프, 장전, 장착 상태를 GameplayTag로 모으고 `ActionRules`로 입력 차단과 취소를 설정합니다. ([LSActionStateComponent.cpp](Source/LastStand/Character/Components/LSActionStateComponent.cpp))
- 상태 태그: 무적 같은 상태를 스탯 컴포넌트에 태그로 붙여 복제하고 데미지 계산에 반영합니다. 플레이어와 적이 함께 사용합니다. ([LSStatComponent.cpp](Source/LastStand/Character/Components/LSStatComponent.cpp))
- 무기 연출: `FTimeline` 조준 줌, 발사/장전 노티파이의 사운드와 Niagara, 총구에서 탄착점까지 잇는 빔 궤적. ([LSWeaponBase.cpp](Source/LastStand/Item/Equipment/Weapon/LSWeaponBase.cpp))
- 데이터: `UDeveloperSettings`에 지정한 DataTable을 `ULSDataSubsystem`으로 조회합니다. 메시, 위젯, 이펙트 등 에셋은 주로 소프트 레퍼런스로 두고 사용 시점에 로드합니다. ([LSDataSubsystem.h](Source/LastStand/DataTable/LSDataSubsystem.h))
- StateTree 편집 명령: `LS.StateTree.Dump`는 트리를 JSON으로 출력하고, `LS.StateTree.Apply`는 JSON의 노드 값과 바인딩을 트리에 병합합니다. 복사본에서 먼저 컴파일해 오류를 확인합니다. ([LSStateTreeEditCommands.cpp](Source/LastStandEditor/LSStateTreeEditCommands.cpp))
- 테스트: 패키지 빌드한 데디 서버와 클라이언트 실행 스크립트(`RunServer.ps1`, `RunClient.ps1`).

## 리플리케이션 패턴

| 패턴 | 용도 | 예시 |
|---|---|---|
| `ReplicatedUsing` | 상태 전파와 클라이언트 후처리 | `CurrentHealth`, `CurrentAmmo` |
| `COND_SkipOwner` | 소유 클라이언트가 예측한 값은 다시 받지 않음 | `bIsAim` |
| SavedMove 플래그 | 이동 상태를 CMC 예측에 포함 | 달리기, 대시, 로프 점프, 스윙 |
| 커스텀 Root Motion Source | 서버가 확정한 궤적을 보정으로 클라이언트에 동기화 | `FLSRootMotionSource_ParabolicMoveTo` |
| `Reliable` Server RPC | 상태 전환 | `ServerRPCAim`, `ServerRPCReload` |
| `Unreliable` Multicast | 반복 연출 | `MulticastRPCPlayFireEffects` |
| 서버 계산 후 복제 | AI 판단 결과를 클라이언트 애님에 전달 | `CurrentControllerRotation`, `CurrentPhase` |
| `FFastArraySerializer` | 배열 델타 복제 | `FInventoryItemInfoArray` |
| 배열 복제 후 맵 재구성 | 복제되지 않는 `TMap` 대체 | `ReplicatedEquipments` |

## 프로젝트 구조

```
LastStand/
├─ Source/LastStand/
│  ├─ Character/            플레이어, 베이스 캐릭터
│  │  └─ Components/        Stat, Equipment, Inventory, Interaction, Hitbox,
│  │     │                  ServerSideRewind, CharacterMovement, ActionState, RopeAction
│  │     └─ RootMotion/     커스텀 루트모션 소스
│  ├─ AI/                   EnemyBase, AIController
│  │  ├─ Action/            ActionBase, MeleeSweep, Hitscan, SpawnMissile, Knockback, PlayMontage
│  │  ├─ Components/        EventHub, Action, Perception
│  │  ├─ EQS/               타깃 컨텍스트
│  │  └─ StateTree/         Global Task, Task, Condition, Consideration
│  ├─ Projectile/           유도 미사일
│  ├─ Item/                 아이템 배열, 장비, 무기
│  ├─ UI/                   UI 서브시스템, 레이어/슬롯, 위젯, 드래그 오퍼레이션
│  ├─ Animation/            애님 인스턴스, 노티파이
│  ├─ DataTable/ Data/ Settings/
│  ├─ Interface/ Tags/
│  └─ Player/ GameState/ Gamemode/ Props/ Save/
├─ Source/LastStandEditor/  StateTree 편집 명령 (Editor)
├─ Plugins/MapGenerator/    던전 생성 (Runtime, Editor)
└─ Docs/                    보스 StateTree 연결 문서와 JSON
```

## 개발 환경

- 언리얼 엔진 5 소스 빌드
- 모듈: Core, CoreUObject, Engine, InputCore, EnhancedInput, UMG, GameplayTags, NetCore, Slate, SlateCore, AIModule, GameplayTasks, StateTreeModule, GameplayStateTreeModule, Niagara, MapGenerator, OnlineSubsystem(Private)
