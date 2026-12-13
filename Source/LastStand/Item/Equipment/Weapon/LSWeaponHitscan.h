// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Item/Equipment/Weapon/LSWeaponBase.h"
#include "Character/Components/LSServerSideRewindComponent.h"
#include "LSWeaponHitscan.generated.h"

class UNiagaraSystem;
class UMaterialInterface;

/**
 * 
 */
UCLASS()
class LASTSTAND_API ALSWeaponHitscan : public ALSWeaponBase
{
	GENERATED_BODY()
	
public:
	virtual void LaunchWeapon() override;

	virtual void ReleaseWeapon() override;
	
	virtual void UnEquipped() override;

	virtual void ReloadWeapon() override;

	virtual void CancelReload() override;

protected:
	virtual void InitEquipment() override;

	// 활성화 시 초기 탄약 전파
	virtual void ActivateEquipment() override;

	// 넷 롤별 정리 (무기별 타이머)
	virtual void CleanupOnServer() override;
	virtual void CleanupOnLocalClient() override;

	// 탄약 OnRep → 로컬 플레이어 HUD로 AmmoEvent 전파
	UFUNCTION()
	void OnRep_MaxAmmo();

	UFUNCTION()
	void OnRep_CurrentAmmo();

	void BroadcastAmmoToUI();

	void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// 발사/장전 헬퍼
	void Fire();
	void FinishReload();

	// 이 무기 탄약(WeaponData.AmmoName)의 예비 잔량 (owner EquipmentComponent 캐시). 없으면 0
	int32 GetReserveAmmo() const;

	// 로컬 연사 가드 (LaunchIntervalTime 동안 로컬 이펙트/몽타주 재실행 차단)
	void OnLocalFireReady();

	// 이펙트, UI 등 로컬 실행 헬퍼 (예측 트레이스 구간 전달). 로컬 명중 시 피격 적 액터 반환(미명중 nullptr)
	AActor* PlayWeaponLocalEvent(const FVector& Start, const FVector& End);

	// 궤적 + 착탄 이펙트/데칼을 실제로 스폰 (렌더링 머신에서만 실행). TracerEnd: 궤적 끝점
	void PlayFireEffects(bool bHit, const FVector& ImpactPoint, const FVector& ImpactNormal, const FVector& TracerEnd);

	// 총구 → TracerEnd 총알 궤적 스폰 (BeamStart/BeamEnd 전달)
	void SpawnTracerEffect(const FVector& TracerEnd);

	// Server RPC (소유 클라이언트 → 서버). HitActor: 로컬 명중 적(없으면 null). 리와인드 시각은 서버가 측정한 핑으로 계산
	UFUNCTION(Server, Reliable)
	void ServerRPCFire(const FVector& TraceStart, const FVector& TraceEnd, AActor* HitActor);

	UFUNCTION(Server, Reliable)
	void ServerRPCReload();

	// Multicast RPC (서버 → 전 머신, 총구→착탄점 디버그 라인)
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastRPCDrawFireLine(const FVector& EndPoint, bool bHit);

	// Client RPC (서버 → 쏜 클라, SSR 판정 결과 디버그 표시). 적 컴포넌트는 서버 소유라 쏜 사람 소유인 무기로 전달
	UFUNCTION(Client, Unreliable)
	void ClientRPCDrawRewindDebug(ULSServerSideRewindComponent* SSR, const FRewindDebugInfo& Info);

	// 서버 → 전 머신 전파. 소유(로컬 조종) 클라는 이미 로컬 재생했으므로 스킵
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastRPCPlayMontage(EWeaponMontageType MontageType);

	// 서버 → 전 머신, 발사 이펙트(궤적/착탄/데칼). 소유 클라는 로컬 재생했으므로 스킵
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastRPCPlayFireEffects(bool bHit, FVector_NetQuantize ImpactPoint, FVector_NetQuantizeNormal ImpactNormal, FVector_NetQuantize TracerEnd);

	// 타이머 / 상태
	FTimerHandle LaunchTimerHandle;
	FTimerHandle ReloadTimerHandle;

	// 로컬 연사 가드
	bool bLocalFireReady = true;
	FTimerHandle LocalFireTimerHandle;

	UPROPERTY(Replicated)
	bool bIsReloading = false;

public:
	virtual bool IsReloading() const override { return bIsReloading; }

protected:

	// 서버 연사속도 가드용 마지막 발사 시각
	float LastFireServerTime = 0.0f;

	// 아이템 관련 정보
	UPROPERTY(ReplicatedUsing = OnRep_MaxAmmo)
	uint32 MaxAmmo;

	UPROPERTY(ReplicatedUsing = OnRep_CurrentAmmo)
	uint32 CurrentAmmo;

	UPROPERTY(Replicated)
	uint32 MaxRange;

	// 발사 데미지
	int32 Damage = 0;

	// 히트박스 판정용 트레이스 채널 (기본 Hitscan). BP에서 변경 가능
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Trace")
	TEnumAsByte<ECollisionChannel> HitscanTraceChannel = ECC_GameTraceChannel1;

	// 발사 궤적 디버그 라인(총구→착탄점) 멀티캐스트 표시. 빨강=명중, 초록=미명중
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Weapon|Debug")
	bool bDrawFireLineDebug = false;
	
	UPROPERTY(Replicated)
	float ShotGroupRadius;

	UPROPERTY(Replicated)
	float LaunchIntervalTime;

	UPROPERTY(Replicated)
	float ReloadIntervalTime;

	UPROPERTY(Replicated)
	bool bIsRapidFire;

	UPROPERTY()
	FName MuzzleName;

	// 착탄 이펙트 캐시 (InitEquipment에서 로드, 데디 서버는 스킵)
	UPROPERTY()
	TObjectPtr<UNiagaraSystem> ImpactEffect;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> ImpactDecal;

	// 총알 궤적 이펙트 캐시 (InitEquipment에서 로드, 데디 서버는 스킵)
	UPROPERTY()
	TObjectPtr<UNiagaraSystem> TracerEffect;
};
