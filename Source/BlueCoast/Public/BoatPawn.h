#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "InputActionValue.h"
#include "BoatCatalog.h"
#include "BlueCoastTypes.h"
#include "BoatTuning.h"
#include "BoatPawn.generated.h"

class UStaticMeshComponent;
class UBoxComponent;
class UStaticMesh;
class USpringArmComponent;
class UCameraComponent;
class UAudioComponent;
class UInputAction;
class UInputMappingContext;
class UWaterBodyComponent;
class USoundBase;
class UMaterialInstanceDynamic;

UENUM(BlueprintType)
enum class EBoatCameraMode : uint8
{
	Chase,
	/** First person: the driver's eyes at the helm (head sways with the boat, horizon partly stabilised). */
	Helm,
	Bow,
	WaterLevel
};

/**
 * A player-driven boat. The hull is a physics body. Each tick it gets:
 *  - buoyancy from a grid of pontoons that sample the Water plugin's ocean waves,
 *  - forward, lateral and planing-hump hydrodynamic drag,
 *  - planing lift and bow rise,
 *  - propeller (or jet) thrust at the stern, vectored by the steering angle.
 */
UCLASS(Config = Game)
class BLUECOAST_API ABoatPawn : public APawn
{
	GENERATED_BODY()

public:
	ABoatPawn();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Set before FinishSpawning (deferred spawn) or in the editor. Replicated to every player. */
	void SetBoatIndex(int32 InIndex);
	/** The player's garage build (colours, engine, prop...). Server sets it; replicated so everyone sees the same boat. */
	void SetLoadout(const FBoatLoadout& InLoadout);
	const FBoatLoadout& GetLoadout() const { return Loadout; }
	/** Server setting: whether boats collide with each other. Replicated. */
	void SetCollidesWithBoats(bool bCollide);
	/** Field of view / wheel inversion from the player's options. */
	void ApplyPlayerOptions(const FBlueCoastPlayerOptions& Options);

	int32 GetBoatIndex() const { return BoatIndex; }
	const FBoatSpec& GetSpec() const { return Spec; }
	float GetSpeedKnots() const { return SpeedKnots; }
	float GetRPM() const { return EngineRPM; }
	float GetThrottle() const { return Throttle; }
	float GetSteer() const { return Steer; }
	EBoatCameraMode GetCameraMode() const { return CameraMode; }
	const FBoatTuning& GetTuning() const { return Tuning; }
	float GetPropRPM() const { return EngineRPM / FMath::Max(Tuning.GearRatio, 1.0f); }
	bool HasWaterBody() const { return WaterBody.IsValid(); }
	float GetSubmergedFraction() const { return SubmergedFraction; }

protected:
	virtual void BeginPlay() override;

	/** Physics body: a box sized to the hull (length x beam x hull height). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boat") TObjectPtr<UBoxComponent> Body;
	/** Visual hull mesh (no collision). Placeholder box until a real mesh is set in the catalog. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boat") TObjectPtr<UStaticMeshComponent> Hull;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boat") TObjectPtr<USpringArmComponent> SpringArm;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boat") TObjectPtr<UCameraComponent> Camera;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boat") TObjectPtr<UAudioComponent> EngineAudio;

	/** Index into UBoatCatalog. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_BoatIndex, Category = "Boat") int32 BoatIndex = 0;

	UPROPERTY(ReplicatedUsing = OnRep_Loadout) FBoatLoadout Loadout;
	UPROPERTY(ReplicatedUsing = OnRep_CollidesWithBoats) bool bCollidesWithBoats = true;
	/** Controls as driven by the owning player, replicated to everyone else (props, engine sound, wake). */
	UPROPERTY(Replicated) float RepThrottle = 0.0f;
	UPROPERTY(Replicated) float RepSteer = 0.0f;

	/** Air drag area factor: frontal area (m^2) per metre of beam times hull height above water. */
	UPROPERTY(EditAnywhere, Category = "Boat|Physics") float WindageCoefficient = 0.9f;

	/** Yaw applied to imported boat meshes. Set MeshYawDeg=180 under [/Script/BlueCoast.BoatPawn] in DefaultGame.ini if boats look backwards. */
	UPROPERTY(Config, EditAnywhere, Category = "Boat") float MeshYawDeg = 0.0f;

	/** Used when the boat spec has no EngineSoundPath. Should be a looping engine sound. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boat") TObjectPtr<USoundBase> DefaultEngineSound;

	/** Sea level used when the level has no Water Body. */
	UPROPERTY(EditAnywhere, Category = "Boat|Physics") float FallbackSeaLevelZ = 0.0f;
	/** Fraction of hull height under water at rest. */
	UPROPERTY(EditAnywhere, Category = "Boat|Physics", meta = (ClampMin = "0.1", ClampMax = "0.8")) float DesignDraftFraction = 0.35f;
	UPROPERTY(EditAnywhere, Category = "Boat|Physics", meta = (ClampMin = "0.05", ClampMax = "2.0")) float BuoyancyDampingRatio = 0.55f;
	/** How much more the hull resists sliding sideways than moving forward. */
	UPROPERTY(EditAnywhere, Category = "Boat|Physics") float LateralDragMultiplier = 30.0f;
	UPROPERTY(EditAnywhere, Category = "Boat|Physics", meta = (ClampMin = "2")) int32 PontoonsX = 5;
	UPROPERTY(EditAnywhere, Category = "Boat|Physics", meta = (ClampMin = "2")) int32 PontoonsY = 3;
	/** Propulsive efficiency used to turn engine power into thrust. */
	UPROPERTY(EditAnywhere, Category = "Boat|Physics") float PropEfficiency = 0.55f;

	/** Keyboard throttle lever speed (full range per second). */
	UPROPERTY(EditAnywhere, Category = "Boat|Input") float KeyboardThrottleRate = 0.6f;
	UPROPERTY(EditAnywhere, Category = "Boat|Input") float KeyboardSteerRate = 2.0f;
	UPROPERTY(EditAnywhere, Category = "Boat|Input") float LookSensitivity = 1.5f;
	UPROPERTY(EditAnywhere, Category = "Boat|Input") float LookAutoCenterDelay = 2.5f;
	/** Wheel pedals: axis reports -1..1 over the pedal's travel (most wheels). Set false if it reports 0..1. */
	UPROPERTY(EditAnywhere, Category = "Boat|Input|Wheel") bool bWheelPedalFullRange = true;
	/** Wheel pedals: flip the pedal axes if pressing reads as releasing. */
	UPROPERTY(EditAnywhere, Category = "Boat|Input|Wheel") bool bInvertWheelPedals = false;
	UPROPERTY(EditAnywhere, Category = "Boat|Input|Wheel") bool bInvertWheelSteering = false;
	/** Raw Input key names for the wheel. Change these to match your wheel. */
	UPROPERTY(EditAnywhere, Category = "Boat|Input|Wheel") FName WheelSteerAxis = TEXT("GenericUSBController_Axis1");
	UPROPERTY(EditAnywhere, Category = "Boat|Input|Wheel") FName WheelThrottleAxis = TEXT("GenericUSBController_Axis2");
	UPROPERTY(EditAnywhere, Category = "Boat|Input|Wheel") FName WheelReverseAxis = TEXT("GenericUSBController_Axis3");
	UPROPERTY(EditAnywhere, Category = "Boat|Input|Wheel") FName WheelCameraButton = TEXT("GenericUSBController_Button1");
	UPROPERTY(EditAnywhere, Category = "Boat|Input|Wheel") FName WheelFirstPersonButton = TEXT("GenericUSBController_Button3");
	UPROPERTY(EditAnywhere, Category = "Boat|Input|Wheel") FName WheelResetButton = TEXT("GenericUSBController_Button2");
	UPROPERTY(EditAnywhere, Category = "Boat|Input|Wheel") FName WheelPrevBoatButton = TEXT("GenericUSBController_Button5");
	UPROPERTY(EditAnywhere, Category = "Boat|Input|Wheel") FName WheelNextBoatButton = TEXT("GenericUSBController_Button6");

private:
	UFUNCTION() void OnRep_BoatIndex();
	UFUNCTION() void OnRep_Loadout();
	UFUNCTION() void OnRep_CollidesWithBoats();
	UFUNCTION(Server, Unreliable) void ServerSendControls(float InThrottle, float InSteer);
	UFUNCTION(Server, Reliable) void ServerResetBoat();
	UFUNCTION(Server, Reliable) void ServerSwitchBoat(int32 Direction);
	void DoResetBoat();
	void ApplyLoadoutVisuals();
	void ApplyWind();

	/** Stock boat + loadout -> Spec and Tuning (length, power, prop). */
	void RebuildSpec();
	/** Re-applies everything after the boat or loadout changed (also on clients when it replicates). */
	void RefreshBoat();
	void BuildProps();
	void UpdateProps(float Dt);
	void OnFirstPerson(const FInputActionValue& V);

	void ApplySpecToComponents();
	void ApplyPhysicsSetup();
	void BuildPontoons();
	void BuildInput();
	void FindWaterBody();
	float SampleWaterZ(const FVector& WorldPos) const;
	void SnapToWater();

	void UpdateControls(float Dt);
	void UpdateEngine(float Dt);
	void ApplyBuoyancy();
	void ApplyHydrodynamics();
	void ApplyThrust();
	void UpdateCamera(float Dt);
	void UpdateAudio();

	float ReadPedal(float Raw) const;

	// Input handlers
	void OnThrottleKeys(const FInputActionValue& V);
	void OnThrottleKeysDone(const FInputActionValue& V);
	void OnThrottleAnalog(const FInputActionValue& V);
	void OnThrottleAnalogDone(const FInputActionValue& V);
	void OnWheelThrottle(const FInputActionValue& V);
	void OnWheelThrottleDone(const FInputActionValue& V);
	void OnWheelReverse(const FInputActionValue& V);
	void OnWheelReverseDone(const FInputActionValue& V);
	void SetWheelPedals(float NewThrottleRaw, float NewReverseRaw);
	void OnSteerKeys(const FInputActionValue& V);
	void OnSteerKeysDone(const FInputActionValue& V);
	void OnSteerAnalog(const FInputActionValue& V);
	void OnSteerAnalogDone(const FInputActionValue& V);
	void OnLook(const FInputActionValue& V);
	void OnLookStick(const FInputActionValue& V);
	void OnCycleCamera(const FInputActionValue& V);
	void OnNextBoat(const FInputActionValue& V);
	void OnPrevBoat(const FInputActionValue& V);
	void OnResetBoat(const FInputActionValue& V);
	void RequestSwitchBoat(int32 Direction);

	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> MappingContext;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_ThrottleKeys;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_ThrottleAnalog;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_WheelThrottle;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_WheelReverse;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_SteerKeys;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_SteerAnalog;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Look;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_LookStick;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_CycleCamera;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_FirstPerson;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_NextBoat;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_PrevBoat;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_ResetBoat;

	UPROPERTY() TObjectPtr<UStaticMesh> PlaceholderMesh;

	TWeakObjectPtr<UWaterBodyComponent> WaterBody;

	FBoatSpec Spec;
	FBoatTuning Tuning;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> PropComps;
	float PropAngle = 0.0f;
	int32 PropsPerEngine = 1;
	// first-person head motion
	FVector PrevVelocity = FVector::ZeroVector;
	FVector HeadOffset = FVector::ZeroVector;
	FVector HalfExtent = FVector(350.0, 125.0, 65.0); // cm, body-local
	TArray<FVector> Pontoons; // local space

	// Control state
	float Throttle = 0.0f;       // -1..1 lever position
	float Steer = 0.0f;          // -1..1
	float KeyThrottleInput = 0.0f;
	float KeySteerInput = 0.0f;
	float KeySteerSmoothed = 0.0f;
	float AnalogSteer = 0.0f;
	bool bAnalogSteerActive = false;
	float AnalogThrottle = 0.0f;
	bool bAnalogThrottleEvent = false;
	float WheelThrottleValue = 0.0f;
	float WheelReverseValue = 0.0f;
	float WheelThrottleRaw = 0.0f;
	float WheelReverseRaw = 0.0f;
	bool bWheelPedalEvent = false;

	// Engine
	float EngineRPM = 0.0f;
	float EngineLoad = 0.0f;
	float MaxThrustN = 0.0f;
	float ForwardDragCoeff = 0.0f; // N per (m/s)^2

	// Telemetry
	float SpeedKnots = 0.0f;
	float SubmergedFraction = 0.0f;

	// Camera
	EBoatCameraMode CameraMode = EBoatCameraMode::Chase;
	float LookYaw = 0.0f;
	float LookPitch = 0.0f;
	float TimeSinceLook = 100.0f;
	int32 PendingBoatSwitch = 0;

	// Networking
	float ControlSendTimer = 0.0f;
	float FovOffset = 0.0f;
	float LastSentThrottle = 0.0f;
	float LastSentSteer = 0.0f;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> HullMID;
};
