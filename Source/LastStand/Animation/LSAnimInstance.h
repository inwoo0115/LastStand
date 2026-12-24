// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "LSAnimInstance.generated.h"

/**
 * 
 */
UCLASS()
class LASTSTAND_API ULSAnimInstance : public UAnimInstance
{
	GENERATED_BODY()
	
public:
	ULSAnimInstance();

	virtual void NativeInitializeAnimation() override;

	virtual void NativeUpdateAnimation(float DeltaSceonds) override;

public:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Character")
	TObjectPtr<class ALSPlayerCharacter> Owner;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Character")
	TObjectPtr<class UCharacterMovementComponent> Movement;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character")
	float Velocity;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character")
	uint8 bIsFalling;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character")
	uint8 bIsSwinging;

	// 로프 착지 점프 중
	UPROPERTY(BlueprintReadOnly, Category = "Rope")
	uint8 bIsRoping = false;

	// 로프 앵커 (월드, 왼팔 IK 목표)
	UPROPERTY(BlueprintReadOnly, Category = "Rope")
	FVector RopeAnchor = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Rope")
	float RopeIKAlpha = 0.0f;

	// 스윙 중 몸을 로프 방향으로 기울이는 회전 (컴포넌트 공간, pelvis에 Add)
	UPROPERTY(BlueprintReadOnly, Category = "Rope")
	FRotator RopeTilt = FRotator::ZeroRotator;

	// 기울기 비율 (1 = 로프 방향과 완전히 일치)
	UPROPERTY(EditDefaultsOnly, Category = "Rope", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float RopeTiltWeight = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character")
	FVector Axis;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character")
	float Yaw;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character")
	float Pitch;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character")
	float Roll;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character")
	uint8 bIsAim;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character")
	uint8 bIsRun;
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character")
	uint8 bIsMontagePlaying;

	// 에임 보간 변수
	UPROPERTY(BlueprintReadOnly, Category = "Aim")
	float AimBlendAlpha = 0.f;

protected:
	// 로프 IK/기울기 갱신
	void UpdateRopeAnimation(float DeltaSeconds);
};
