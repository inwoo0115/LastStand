// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Character/LSCharacterBase.h"
#include "InputActionValue.h"
#include "Character/Components/LSCharacterMovementComponent.h"
#include "LSPlayerCharacter.generated.h"

/**
 * 
 */
UCLASS()
class LASTSTAND_API ALSPlayerCharacter : public ALSCharacterBase
{
	GENERATED_BODY()
	
public:
	ALSPlayerCharacter(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;

	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

	bool GetIsAim();

	bool GetIsRun();

	// 서버(CMC PerformDash) → 타 클라 대시 몽타주. 소유 클라는 로컬 재생했으므로 스킵
	UFUNCTION(NetMulticast, Reliable)
	void MulticastRPCPlayDashMontage(ELSDashDirection Direction);

	// 로프 점프(Landing) 몽타주. 로프 컴포넌트가 각 머신에서 호출
	void PlayRopeJumpMontage();

	// 로프 스윙(Swing) 시작 몽타주. 로프 컴포넌트가 각 머신에서 호출
	void PlayRopeSwingMontage();

	// 로프 점프 몽타주 재생 중인지 (블렌드 아웃이 시작되면 false)
	bool IsRopeJumpMontageActive() const;

	class ULSRopeActionComponent* GetRopeActionComponent() const { return RopeActionComponent; }

protected:
	void Move(const FInputActionValue& Value);

	void Look(const FInputActionValue& Value);

	void Walk(const FInputActionValue& Value);

	void Interact(const FInputActionValue& Value);

	void Dash();

	// 방향별 대시 몽타주 재생
	void PlayDashMontage(ELSDashDirection Direction);

	void Jump();

	void Attack();

	void Aim();

	void Release();

	void AimRelease();

	void Reload();

	void SelectMainWeapon(const FInputActionValue& Value);

	void SelectSubWeapon(const FInputActionValue& Value);

	void RopeAction();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<class UInputAction> JumpAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<class UInputAction> LookAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<class UInputAction> MoveAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<class UInputAction> WalkAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<class UInputAction> InteractAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<class UInputAction> DashAction;

	// 방향별 대시 몽타주 (이동은 CMC 루트모션 소스가 담당 → 애님 루트모션 끄기)
	UPROPERTY(EditDefaultsOnly, Category = "Dash")
	TMap<ELSDashDirection, TSoftObjectPtr<class UAnimMontage>> DashMontages;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<class UInputAction> AttackAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<class UInputAction> AimAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<class UInputAction> ReloadAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<class UInputAction> SelectMainAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<class UInputAction> SelectSubAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<class UInputAction> RopeActionInput;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<class ULSRopeActionComponent> RopeActionComponent;

	// 로프 점프(Landing)
	UPROPERTY(EditDefaultsOnly, Category = "Rope")
	TSoftObjectPtr<class UAnimMontage> RopeJumpMontage;

	// 로프 스윙(Swing) 시작
	UPROPERTY(EditDefaultsOnly, Category = "Rope")
	TSoftObjectPtr<class UAnimMontage> RopeSwingMontage;

	// RPC
	void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// 토글 결과를 서버에 전달 (애님용 bIsRun 동기화, 이동 속도는 CMC 플래그)
	UFUNCTION(Server, Reliable)
	void ServerRPCRun(bool bNewRun);

	UFUNCTION(Server, Reliable)
	void ServerRPCInteract();

	UFUNCTION(Server, Reliable)
	void ServerRPCAim(bool bNewAim);

	UFUNCTION(Server, Reliable)
	void ServerRPCFocusMainWeapon();

	UFUNCTION(Server, Reliable)
	void ServerRPCFocusSubWeapon();

	// Character State flag (소유 클라는 로컬 세팅 → COND_SkipOwner)
	UPROPERTY(Replicated)
	bool bIsRun = false;

	UPROPERTY(Replicated)
	bool bIsAim = false;

	// Aim Timer
	UPROPERTY(EditAnywhere, Category = Aim, meta = (AllowPrivateAccess = "true"))
	float AimRemainTime = 3.0f;

	FTimerHandle AimRemainTimerHandle;

	bool bIsAimActionActive = false;

	// 공격 입력 유지 중 (소유 클라 로컬 전용). 유지하는 동안 조준 포즈를 풀지 않음
	bool bIsAttackHeld = false;

	void OnAimRemainTimeout();
};
