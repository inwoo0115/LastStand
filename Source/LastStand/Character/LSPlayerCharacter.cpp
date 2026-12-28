// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/LSPlayerCharacter.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/LSInteractionComponent.h"
#include "Components/LSEquipmentComponent.h"
#include "Net/UnrealNetwork.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/LSActionStateComponent.h"
#include "Tags/LSGameplayTags.h"
#include "Components/LSRopeActionComponent.h"

ALSPlayerCharacter::ALSPlayerCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	RopeActionComponent = CreateDefaultSubobject<ULSRopeActionComponent>(TEXT("RopeAction"));
}

void ALSPlayerCharacter::BeginPlay()
{
	Super::BeginPlay();
}

void ALSPlayerCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	auto EnhancedInputComponent = CastChecked<UEnhancedInputComponent>(PlayerInputComponent);

	// Bind Action
	EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Started, this, &ALSPlayerCharacter::Jump);
	EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &ALSPlayerCharacter::Move);
	EnhancedInputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this, &ALSPlayerCharacter::Look);
	EnhancedInputComponent->BindAction(WalkAction, ETriggerEvent::Started, this, &ALSPlayerCharacter::Walk);
	EnhancedInputComponent->BindAction(InteractAction, ETriggerEvent::Started, this, &ALSPlayerCharacter::Interact);
	EnhancedInputComponent->BindAction(DashAction, ETriggerEvent::Started, this, &ALSPlayerCharacter::Dash);
	EnhancedInputComponent->BindAction(AttackAction, ETriggerEvent::Started, this, &ALSPlayerCharacter::Attack);
	EnhancedInputComponent->BindAction(AimAction, ETriggerEvent::Started, this, &ALSPlayerCharacter::Aim);
	EnhancedInputComponent->BindAction(AttackAction, ETriggerEvent::Completed, this, &ALSPlayerCharacter::Release);
	EnhancedInputComponent->BindAction(AimAction, ETriggerEvent::Completed, this, &ALSPlayerCharacter::AimRelease);
	EnhancedInputComponent->BindAction(ReloadAction, ETriggerEvent::Started, this, &ALSPlayerCharacter::Reload);
	EnhancedInputComponent->BindAction(SelectMainAction, ETriggerEvent::Started, this, &ALSPlayerCharacter::SelectMainWeapon);
	EnhancedInputComponent->BindAction(SelectSubAction, ETriggerEvent::Started, this, &ALSPlayerCharacter::SelectSubWeapon);
	EnhancedInputComponent->BindAction(RopeActionInput, ETriggerEvent::Started, this, &ALSPlayerCharacter::RopeAction);

}

bool ALSPlayerCharacter::GetIsAim()
{
	return bIsAim;
}

bool ALSPlayerCharacter::GetIsRun()
{
	return bIsRun;
}

void ALSPlayerCharacter::Move(const FInputActionValue& Value)
{
	FVector2D Movement = Value.Get<FVector2D>();

	FRotator Rotation = GetControlRotation();
	FRotator YawRotation(0.0f, Rotation.Yaw, 0.0f);

	FVector ForwardVector = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
	FVector RightVector = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

	AddMovementInput(ForwardVector, Movement.X);
	AddMovementInput(RightVector, Movement.Y);
}

void ALSPlayerCharacter::Look(const FInputActionValue& Value)
{
	FVector2D Movement = Value.Get<FVector2D>();


	AddControllerPitchInput(Movement.Y * -1);
	AddControllerYawInput(Movement.X);
}

void ALSPlayerCharacter::Walk(const FInputActionValue& Value)
{
	// 로컬 즉시 토글 → CMC 플래그로 이동 속도 예측, 서버엔 애님용 상태 전달
	bIsRun = !bIsRun;
	GetLSCharacterMovement()->SetWantsToRun(bIsRun);
	ServerRPCRun(bIsRun);
}

void ALSPlayerCharacter::Interact(const FInputActionValue& Value)
{
	ServerRPCInteract();
}

void ALSPlayerCharacter::Dash()
{
	ULSCharacterMovementComponent* CMC = GetLSCharacterMovement();
	if (!CMC || !CMC->CanDash() || !ActionState->CanPerformAction(LSActionTags::Action_Dash))
	{
		return;
	}

	const ELSDashDirection Direction = CMC->GetDashDirectionType(CMC->GetDashDirection());
	const TSoftObjectPtr<UAnimMontage>* Found = DashMontages.Find(Direction);
	if (!Found || Found->IsNull())
	{
		return;
	}

	ActionState->CancelStatesFor(LSActionTags::Action_Dash);
	Equipments->ReleaseEquipment();

	PlayDashMontage(Direction);
	CMC->RequestDash();
}

void ALSPlayerCharacter::PlayDashMontage(ELSDashDirection Direction)
{
	if (const TSoftObjectPtr<UAnimMontage>* Found = DashMontages.Find(Direction))
	{
		if (UAnimMontage* Montage = Found->LoadSynchronous())
		{
			PlayAnimMontage(Montage);
		}
	}
}

void ALSPlayerCharacter::MulticastRPCPlayDashMontage_Implementation(ELSDashDirection Direction)
{
	// 소유 클라는 입력 시 이미 재생 → 중복 방지
	if (IsLocallyControlled())
	{
		return;
	}

	PlayDashMontage(Direction);
}

void ALSPlayerCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// 로컬 제외 나머지 클라이언트에게만 리플리케이트 (COND_SkipOwner)
	DOREPLIFETIME_CONDITION(ALSPlayerCharacter, bIsAim, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(ALSPlayerCharacter, bIsRun, COND_SkipOwner);
}

void ALSPlayerCharacter::ServerRPCInteract_Implementation()
{
	Interaction->Interact();
}

void ALSPlayerCharacter::ServerRPCRun_Implementation(bool bNewRun)
{
	// 이동 속도는 CMC가 처리 → 여기선 타 클라 애님용 상태만
	bIsRun = bNewRun;
}

void ALSPlayerCharacter::Jump()
{
	if (IsLocallyControlled())
	{
		Super::Jump();
	}
}

void ALSPlayerCharacter::OnAimRemainTimeout()
{
	if (!bIsAimActionActive)
	{
		bIsAim = false;
		ServerRPCAim(false);
	}
}

void ALSPlayerCharacter::Aim()
{
	Equipments->Aim();
	bIsAim = true;
	bIsAimActionActive = true;
	ServerRPCAim(true);
}


void ALSPlayerCharacter::Attack()
{
	if (!ActionState->CanPerformAction(LSActionTags::Action_Fire))
	{
		return;
	}

	// 발사 유지 중에는 조준 포즈 유지 → 이전 발사의 잔여 타이머 제거 (타이머는 Release에서 시작)
	bIsAttackHeld = true;
	GetWorldTimerManager().ClearTimer(AimRemainTimerHandle);

	Equipments->LaunchEquipment();

	if (!bIsAimActionActive)
	{
		bIsAim = true;
		ServerRPCAim(true);
	}
}


void ALSPlayerCharacter::Release()
{
	Equipments->ReleaseEquipment();
	bIsAttackHeld = false;

	// 조준 입력이 없으면 발사 종료 시점부터 AimRemainTime 동안 조준 포즈 유지
	if (!bIsAimActionActive)
	{
		GetWorldTimerManager().SetTimer(AimRemainTimerHandle, this, &ALSPlayerCharacter::OnAimRemainTimeout, AimRemainTime, false);
	}
}

void ALSPlayerCharacter::AimRelease()
{
	Equipments->AimRelease();
	bIsAimActionActive = false;

	// 발사 유지 중이면 줌만 풀고 조준 포즈는 유지 → 해제는 Release의 타이머가 처리
	if (bIsAttackHeld)
	{
		return;
	}

	bIsAim = false;
	ServerRPCAim(false);
}

void ALSPlayerCharacter::ServerRPCAim_Implementation(bool bNewAim)
{
	// 서버 변수 변경 → COND_SkipOwner로 소유 클라 제외 나머지에 리플리케이트
	bIsAim = bNewAim;
}

void ALSPlayerCharacter::Reload()
{
	if (!ActionState->CanPerformAction(LSActionTags::Action_Reload))
	{
		return;
	}

	Equipments->Reload();
}

void ALSPlayerCharacter::SelectMainWeapon(const FInputActionValue& Value)
{
	ServerRPCFocusMainWeapon();
}

void ALSPlayerCharacter::SelectSubWeapon(const FInputActionValue& Value)
{
	ServerRPCFocusSubWeapon();
}

void ALSPlayerCharacter::RopeAction()
{
	if (!GetLSCharacterMovement()->IsSwinging() && !ActionState->CanPerformAction(LSActionTags::Action_Rope))
	{
		return;
	}

	RopeActionComponent->TryRopeAction();
}

void ALSPlayerCharacter::PlayRopeJumpMontage()
{
	if (UAnimMontage* Montage = RopeJumpMontage.LoadSynchronous())
	{
		PlayAnimMontage(Montage);
	}
}

void ALSPlayerCharacter::PlayRopeSwingMontage()
{
	if (UAnimMontage* Montage = RopeSwingMontage.LoadSynchronous())
	{
		PlayAnimMontage(Montage);
	}
}

bool ALSPlayerCharacter::IsRopeJumpMontageActive() const
{
	// Montage_IsActive(nullptr)은 "아무 몽타주나 재생 중"이므로 null을 먼저 거름
	const UAnimMontage* Montage = RopeJumpMontage.Get();
	const UAnimInstance* AnimInstance = GetMesh()->GetAnimInstance();
	return Montage && AnimInstance && AnimInstance->Montage_IsActive(Montage);
}

void ALSPlayerCharacter::ServerRPCFocusMainWeapon_Implementation()
{
	Equipments->FocusEquipmentByType(EEquipmentType::Main);
}

void ALSPlayerCharacter::ServerRPCFocusSubWeapon_Implementation()
{
	Equipments->FocusEquipmentByType(EEquipmentType::Sub);
}
