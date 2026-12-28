// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Equipment/Weapon/LSWeaponBase.h"
#include "DataTable/LSDataSubsystem.h"
#include "DataTable/LSWeaponData.h"
#include "Components/TimelineComponent.h"
#include "Character/LSCharacterBase.h"
#include "Net/UnrealNetwork.h"
#include "Data/LSWeaponInfoData.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/Character.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimInstance.h"
#include "UI/LSUISubsystem.h"
#include "Blueprint/UserWidget.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "Interface/LSActionStateComponentInterface.h"
#include "Character/Components/LSActionStateComponent.h"


ALSWeaponBase::ALSWeaponBase()
{
	WeaponMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("WeaponMesh"));
	WeaponMesh->SetupAttachment(Root);
}

void ALSWeaponBase::LaunchWeapon()
{
}

void ALSWeaponBase::ReleaseWeapon()
{
}

void ALSWeaponBase::Equipped()
{
}

void ALSWeaponBase::UnEquipped()
{
	Super::UnEquipped();
}

void ALSWeaponBase::ReloadWeapon()
{
}

void ALSWeaponBase::Aim()
{
	// 무기에 따른 카메라 위치 변경
	if (AimCurveFloat)
	{
		AimTimeline.Play();
	}
}

void ALSWeaponBase::AimRelease()
{
	// 카메라 원 위치
	if (AimCurveFloat)
	{
		AimTimeline.Reverse();
	}
}

void ALSWeaponBase::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// Timeline 업데이트
	AimTimeline.TickTimeline(DeltaSeconds);
}

void ALSWeaponBase::ActivateEquipment()
{
	Super::ActivateEquipment();

	if (WeaponMesh)
	{
		// 일단 No Collision으로 세팅 추후에 콜리전 세팅 할 때 변경
		WeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		WeaponMesh->SetVisibility(true);
	}
	bIsActived = true;

	// 장착 가드 시작: EquipIntervalTime 동안 발사/장전 차단 (서버·클라 각자 로컬)
	bIsEquipping = true;
	const float EquipTime = WeaponData.WeaponDataAsset ? WeaponData.WeaponDataAsset->EquipIntervalTime : 0.0f;
	if (EquipTime > 0.0f)
	{
		GetWorldTimerManager().SetTimer(EquipTimerHandle, this, &ALSWeaponBase::FinishEquip, EquipTime, false);
	}
	else
	{
		bIsEquipping = false;
	}

	// 조준선 위젯 주입 (위젯이므로 소유 로컬 클라에서만)
	ACharacter* OwnerCh = Cast<ACharacter>(GetOwner());
	if (OwnerCh && OwnerCh->IsLocallyControlled())
	{
		if (ULSUISubsystem* Sub = GetGameInstance()->GetSubsystem<ULSUISubsystem>())
		{
			if (UClass* CrosshairClass = WeaponData.CrosshairWidgetClass.LoadSynchronous())
			{
				const FGameplayTag CrosshairTag = FGameplayTag::RequestGameplayTag(FName("UI.Slot.Crosshair"));
				CrosshairSlotHandle = Sub->InjectWidgetToSlot(CrosshairTag, CrosshairClass);
			}

			// 무기 정보 위젯 주입
			if (UClass* InfoClass = WeaponData.WeaponInfoWidgetClass.LoadSynchronous())
			{
				const FGameplayTag WeaponTag = FGameplayTag::RequestGameplayTag(FName("UI.Slot.Weapon"));
				WeaponInfoSlotHandle = Sub->InjectWidgetToSlot(WeaponTag, InfoClass);
			}
		}
	}
}

void ALSWeaponBase::DeActivateEquipment()
{
	Super::DeActivateEquipment();

	// 발사 유지 중 무기 교체 시 이전 무기의 연사 정지 (이후 Release는 새 포커스 무기로만 전달됨)
	ReleaseWeapon();

	if (WeaponMesh)
	{
		WeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		WeaponMesh->SetVisibility(false);
	}
	bIsActived = false;

	// 장착 가드 정리
	GetWorldTimerManager().ClearTimer(EquipTimerHandle);
	bIsEquipping = false;

	// 주입한 조준선/무기정보 위젯 해제 + 에임(줌) 상태 원복 (로컬 정리 공용 헬퍼)
	RemoveCrosshairWidget();
	RemoveWeaponInfoWidget();
	ResetAimState();
}

void ALSWeaponBase::RemoveCrosshairWidget()
{
	// 로컬에서만 유효한 핸들
	if (CrosshairSlotHandle.HandleId != INDEX_NONE)
	{
		if (ULSUISubsystem* Sub = GetGameInstance()->GetSubsystem<ULSUISubsystem>())
		{
			Sub->RemoveWidgetFromSlot(CrosshairSlotHandle);
		}
		CrosshairSlotHandle = FSlotHandle{};
	}
}

void ALSWeaponBase::RemoveWeaponInfoWidget()
{
	// 로컬에서만 유효한 핸들
	if (WeaponInfoSlotHandle.HandleId != INDEX_NONE)
	{
		if (ULSUISubsystem* Sub = GetGameInstance()->GetSubsystem<ULSUISubsystem>())
		{
			Sub->RemoveWidgetFromSlot(WeaponInfoSlotHandle);
		}
		WeaponInfoSlotHandle = FSlotHandle{};
	}
}

void ALSWeaponBase::ResetAimState()
{
	// 에임 타임라인을 시작(비-에임)으로 되돌려 스프링암 기본 길이 복원
	AimTimeline.SetNewTime(0.0f);
	AimTimeline.Stop();
}

FTransform ALSWeaponBase::GetCurrentOwnerCamera()
{
	ALSCharacterBase *Base = Cast<ALSCharacterBase>(GetOwner());
	if (!Base)
	{
		return FTransform::Identity;
	}

	return Base->GetCurrentCameraTransform();
}

float ALSWeaponBase::GetCurrentOwnerSpringArmLength()
{
	ALSCharacterBase* Base = Cast<ALSCharacterBase>(GetOwner());
	if (!Base)
	{
		return 0.0f;
	}

	return Base->GetCurrentSpringArmLength();
}

const FWeaponData ALSWeaponBase::GetWeaponData()
{
	return WeaponData;
}

void ALSWeaponBase::LinkWeaponAnimClassLayer(UClass* LayerClass)
{
	if (!LayerClass)
	{
		return;
	}

	ACharacter* OwnerCh = Cast<ACharacter>(GetOwner());
	if (OwnerCh)
	{
		if (USkeletalMeshComponent* MeshComp = OwnerCh->GetMesh())
		{
			if (UAnimInstance* AnimInstance = MeshComp->GetAnimInstance())
			{
				AnimInstance->LinkAnimClassLayers(LayerClass);
			}
		}
		CurrentAnimLayerClass = LayerClass; // 나중에 Unlink 하려면 캐싱해둠
	}
}

void ALSWeaponBase::UnLinkWeaponAnimClassLayer()
{
	// Animation Layer 해제
	ACharacter* OwnerCh = Cast<ACharacter>(GetOwner());
	if (OwnerCh)
	{
		if (USkeletalMeshComponent* MeshComp = OwnerCh->GetMesh())
		{
			if (UAnimInstance* AnimInstance = MeshComp->GetAnimInstance())
			{
				AnimInstance->UnlinkAnimClassLayers(CurrentAnimLayerClass);
			}
		}
	}
}

void ALSWeaponBase::ApplyWeaponAnimLayer()
{
	if (!WeaponData.WeaponDataAsset)
	{
		return;
	}

	UClass* LayerClass = WeaponData.WeaponDataAsset->AnimLayerClass.LoadSynchronous();
	LinkWeaponAnimClassLayer(LayerClass);
}

void ALSWeaponBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 활성(포커스) 상태였던 무기만 정리 — 비활성 무기는 애님 레이어/위젯/줌을 적용한 적 없음(또는 이미 해제).
	// 무조건 정리하면 현재 포커스 무기의 공유 상태(같은 애님 레이어 언링크, 공유 스프링암 줌)를 잘못 건드림.
	if (bIsActived)
	{
		// 파괴 전 넷 롤별 정리 디스패치
		if (HasAuthority())
		{
			CleanupOnServer();
		}
		else
		{
			// 소유 클라도 비권위이므로 여기에 포함
			CleanupOnClient();
		}

		ACharacter* OwnerCh = Cast<ACharacter>(GetOwner());
		if (OwnerCh && OwnerCh->IsLocallyControlled())
		{
			CleanupOnLocalClient();
		}
	}

	Super::EndPlay(EndPlayReason);
}

void ALSWeaponBase::CleanupOnServer()
{
	// 베이스는 정리할 서버 상태 없음 (하위 클래스에서 확장)
}

void ALSWeaponBase::CleanupOnClient()
{
	// 애님 레이어는 클라(OnRepFocusEquipment)에서 링크됨 → 여기서 언링크
	UnLinkWeaponAnimClassLayer();
}

void ALSWeaponBase::CleanupOnLocalClient()
{
	// 조준선/무기정보 위젯 및 에임(줌) 상태 정리 (무기 파괴로는 안 지워지는 UI/카메라 상태)
	RemoveCrosshairWidget();
	RemoveWeaponInfoWidget();
	ResetAimState();

	// 장착 가드 타이머 정리
	GetWorldTimerManager().ClearTimer(EquipTimerHandle);
}

void ALSWeaponBase::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ALSWeaponBase, WeaponData);
	DOREPLIFETIME(ALSWeaponBase, bIsActived);
	DOREPLIFETIME(ALSWeaponBase, CachedSpringArm);
}

void ALSWeaponBase::BeginPlay()
{
	Super::BeginPlay();

	InitEquipment();
	InitAimCurve();
}

void ALSWeaponBase::InitEquipment()
{
	// 애니메이션 세팅을 위해 클라이언트에서도 각각 데이터 저장
	ULSDataSubsystem* Sub = GetOwner()->GetGameInstance()->GetSubsystem<ULSDataSubsystem>();
	if (!Sub)
	{
		return;
	}

	const FWeaponData* ID = Sub->FindWeapon(ItemName);
	if (!ID)
	{
		return;
	}

	// 정보 저장
	WeaponData = *ID;

	// Spring Arm 캐싱
	ALSCharacterBase* Base = Cast<ALSCharacterBase>(GetOwner());
	if (!Base)
	{
		return;
	}
	CachedSpringArm = Base->GetSpringArmComponent();
}

void ALSWeaponBase::OnRepIsActived()
{
	if (bIsActived)
	{
		ActivateEquipment();

		// 서버 제외 모든 클라에서 장착 몽타주 재생
		PlayWeaponMontage(EWeaponMontageType::Equip);
	}
	else
	{
		DeActivateEquipment();

		// 장착 몽타주 역재생 (무기 집어넣기 연출)
		PlayWeaponMontage(EWeaponMontageType::Equip, true);
	}
}

void ALSWeaponBase::FinishEquip()
{
	bIsEquipping = false;
}

void ALSWeaponBase::PlayWeaponMontage(EWeaponMontageType MontageType, bool bReverse)
{
	if (!WeaponData.WeaponDataAsset)
	{
		return;
	}

	const TSoftObjectPtr<UAnimMontage>* Found = WeaponData.WeaponDataAsset->WeaponMontages.Find(MontageType);
	if (!Found)
	{
		return;
	}

	UAnimMontage* Montage = Found->LoadSynchronous();
	if (!Montage)
	{
		return;
	}

	ACharacter* OwnerCh = Cast<ACharacter>(GetOwner());
	if (!OwnerCh)
	{
		return;
	}

	if (!bReverse)
	{
		// 캐릭터 Mesh의 AnimInstance에서 정방향 재생
		OwnerCh->PlayAnimMontage(Montage);
	}
	else if (USkeletalMeshComponent* Mesh = OwnerCh->GetMesh())
	{
		// 역재생: 몽타주 끝 지점에서 시작해 -1 배속으로 재생 (PlayAnimMontage는 역재생 미지원)
		if (UAnimInstance* AnimInstance = Mesh->GetAnimInstance())
		{
			AnimInstance->Montage_Play(Montage, -1.0f, EMontagePlayReturnType::MontageLength, Montage->GetPlayLength());
		}
	}
}

void ALSWeaponBase::StopWeaponMontage(EWeaponMontageType MontageType)
{
	if (!WeaponData.WeaponDataAsset)
	{
		return;
	}

	const TSoftObjectPtr<UAnimMontage>* Found = WeaponData.WeaponDataAsset->WeaponMontages.Find(MontageType);
	if (!Found)
	{
		return;
	}

	UAnimMontage* Montage = Found->Get();
	ACharacter* OwnerCh = Cast<ACharacter>(GetOwner());
	if (!Montage || !OwnerCh)
	{
		return;
	}

	OwnerCh->StopAnimMontage(Montage);
}

bool ALSWeaponBase::CanOwnerPerform(const FGameplayTag& Action) const
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !OwnerActor->Implements<ULSActionStateComponentInterface>())
	{
		return true;
	}

	ULSActionStateComponent* ActionState = Cast<ILSActionStateComponentInterface>(OwnerActor)->GetActionStateComponent();
	return !ActionState || ActionState->CanPerformAction(Action);
}

void ALSWeaponBase::OnFireNotify(const FWeaponNotifyEffect& Effect)
{
	PlayNotifyEffect(Effect);
}

void ALSWeaponBase::OnReloadNotify(const FWeaponNotifyEffect& Effect)
{
	PlayNotifyEffect(Effect);
}

void ALSWeaponBase::PlayNotifyEffect(const FWeaponNotifyEffect& Effect)
{
	if (!WeaponMesh)
	{
		return;
	}

	// 사운드 — 무기 소켓에 부착 (이동 따라감)
	if (Effect.Sound)
	{
		UGameplayStatics::SpawnSoundAttached(Effect.Sound, WeaponMesh, Effect.SocketName);
	}

	// 나이아가라 이펙트 — 무기 소켓에 부착
	if (Effect.NiagaraEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAttached(
			Effect.NiagaraEffect,
			WeaponMesh,
			Effect.SocketName,
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			EAttachLocation::SnapToTarget,
			true);
	}
}

void ALSWeaponBase::AimUpdate(float Value)
{
	if (!CachedSpringArm)
	{
		return;
	}
	CachedSpringArm->TargetArmLength = Value;
}

void ALSWeaponBase::InitAimCurve()
{
	float EndLength = WeaponData.WeaponDataAsset->TargetArmLength;
	float StartLength = GetCurrentOwnerSpringArmLength();

	// AimTimeline 초기화
	AimCurveFloat = NewObject<UCurveFloat>(this, TEXT("AimCurveFloat"));
	FRichCurve& RichCurve = AimCurveFloat->FloatCurve;
	RichCurve.AddKey(0.0f, StartLength); // 시작 시점
	RichCurve.AddKey(0.1f, EndLength); // 끝 시점
	OnTimelineFloatCallback.BindUFunction(this, FName("AimUpdate"));
	AimTimeline.AddInterpFloat(AimCurveFloat, OnTimelineFloatCallback);
	AimTimeline.SetLooping(false);
	AimTimeline.SetPlayRate(1.0f);
}
