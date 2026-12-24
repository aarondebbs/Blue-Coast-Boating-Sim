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

/** Ignition: Off -> (key) -> KeyOn (warning-horn self test) -> (hold key) -> Cranking -> Running. */
UENUM(BlueprintType)
enum class EEngineState : uint8
{
	Off,
	KeyOn,
	Cranking,
	Running
};

UENUM(BlueprintType)
enum class EBoatCameraMode : uint8
{
	Chase,
	/** First person: the driver's eyes at the helm (head sways with the boat, horizon partly stabilised). */
	Helm,
	Bow,
	WaterLevel,
	/** Free orbit around the boat (mouse/stick), zoom with the wheel; P pauses in single player for photos. */
	Orbit,
	/** Automatic camera that cuts between shots: low tracking, drone, bow, flyby. */
	Cinematic
};

/**
 * A player-driven boat. The hull is a physics body. Each tick it gets:
 *  - buoyancy from a grid of pontoons that sample the Water plugin's ocean waves,
 *  - forward, lateral and planing-hump hydrodynamic drag,
 *  - planing lift and bow rise,
 *  - propeller (or jet) thrust at the stern, vectored by the steering angle.
 */
/** One flat piece of the hull surface used by the pressure model (body-local, cm / m^2). */
struct FBoatHullPanel
{
	FVector Local = FVector::ZeroVector;  // centroid
	FVector Normal = FVector::ZeroVector; // outward (into the water)
	FVector EdgeA = FVector::ZeroVector;  // lower edge mid-point
	FVector EdgeB = FVector::ZeroVector;  // upper edge mid-point
	float AreaM2 = 0.0f;
	float SectionT = 0.0f;                // 0 = transom .. 1 = stem
	float HalfBeamCm = 0.0f;
	int32 Sample = 0;                     // index into HullSamples (shared water height)
	int32 Upstream = -1;                  // bottom panels: same-side bottom panel one section forward (-1 at the stem)
	float TanBeta = 0.3f;                 // bottom panels: tan(local deadrise)
	bool bSide = false;
};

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
	/** Showroom preview (garage/menu stage): no physics, sound, input or replication. Set before FinishSpawning. */
	void SetShowroom(bool bInShowroom) { bShowroom = bInShowroom; }
	/** Server: this boat is driven by an AI skipper (harbour traffic). */
	void SetAIDriven(bool bOn) { bAIDriven = bOn; }
	bool IsAIDriven() const { return bAIDriven; }
	bool IsShowroom() const { return bShowroom; }
	const FBoatLoadout& GetLoadout() const { return Loadout; }
	/** Server setting: whether boats collide with each other. Replicated. */
	void SetCollidesWithBoats(bool bCollide);
	/** Field of view / wheel inversion from the player's options. */
	void ApplyPlayerOptions(const FBlueCoastPlayerOptions& Options);

	int32 GetBoatIndex() const { return BoatIndex; }
	const FBoatSpec& GetSpec() const { return Spec; }
	float GetSpeedKnots() const { return SpeedKnots; }
	float GetRPM() const { return EngineRPM; }
	/** Throttle lever position (-1 reverse .. 1 forward in single-lever mode, 0..1 with gear buttons). */
	float GetThrottle() const { return Throttle; }
	/** Engine power demand 0..1 (lever position past the shift detent). */
	float GetPower() const { return Power; }
	/** Gear actually engaged in the lower unit: -1 reverse, 0 neutral, 1 forward. */
	int32 GetGear() const { return EngagedGear; }
	EEngineState GetEngineState() const { return EngineState; }
	bool IsLanyardAttached() const { return bLanyardOn; }
	/** 0 = trimmed fully in, 1 = top of the trim range, above 1 = tilted (up to TiltMax: trailer position). */
	/** World positions of the propeller hubs (first prop of each engine): prop wash and rooster tail come from here. */
	void GetPropHubs(TArray<FVector>& Out) const;
	float GetTrimPos() const { return TrimPos; }
	/** Engine height on the jack plate, inches (the fixed plate, or the hydraulic plate's current lift). */
	float GetJackPlateIn() const;
	bool HasHydraulicJack() const;
	float GetJackTravelIn() const;
	float GetPropVentilation() const { return PropVentilation; }
	/** Telemetry: running trim, the porpoising limit at this speed (Savitsky / Day & Haag), chine-walk level. */
	float GetRunningTrimDeg() const { return RunningTrimDeg; }
	float GetPorpoiseLimitDeg() const { return PorpoiseLimitDeg; }
	float GetChineWalk() const { return ChineWalk; }
	float GetLastAccelG() const { return LastAccelG; }
	float GetTrimAngleDeg() const;
	bool IsManualGears() const { return bManualGears; }
	/** A short message for the HUD ("Shift to neutral to start" ...), empty when there is none. */
	FString GetHelmMessage() const { return HelmMessageTime > 0.0f ? HelmMessage : FString(); }
	float GetSteer() const { return Steer; }
	EBoatCameraMode GetCameraMode() const { return CameraMode; }
	/** Re-reads key bindings (after the Controls menu changed them). */
	void RebuildInput();
	const FBoatTuning& GetTuning() const { return Tuning; }
	float GetPropRPM() const { return EngineRPM / FMath::Max(Tuning.GearRatio, 1.0f); }
	bool HasWaterBody() const { return WaterBody.IsValid(); }
	/** Sea surface height (world Z, cm) at a point, waves included. */
	float GetWaterHeightAt(const FVector& WorldPos) const { return SampleWaterZ(WorldPos); }
	float GetSubmergedFraction() const { return SubmergedFraction; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
public:
	/** Height (cm) of all boats' wakes at this point, excluding Ignore's own wake. Used for buoyancy and the wake mesh. */
	static float WakeHeightAt(const UWorld* World, const FVector2D& P, const ABoatPawn* Ignore);
protected:
	/** Wake: a trail of points this boat passed; each sends out a ring of waves (together: the V-shaped Kelvin wake). */
	struct FWakeSample { FVector2D P; float Time; float Amp; float Lambda; float Speed; };
	TArray<FWakeSample> WakeTrail;
	float WakeEmitTimer = 0.0f, WakeMeshTimer = 0.0f;
	FVector LastWakePos = FVector::ZeroVector;
	UPROPERTY(Transient) TObjectPtr<class UProceduralMeshComponent> WakeMesh;
	void UpdateWake(float Dt);
	void UpdateWakeMesh();
	bool bShowroom = false;

	/** Physics body: a box sized to the hull (length x beam x hull height). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boat") TObjectPtr<UBoxComponent> Body;
	/** Visual hull mesh (no collision). Placeholder box until a real mesh is set in the catalog. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boat") TObjectPtr<UStaticMeshComponent> Hull;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boat") TObjectPtr<USpringArmComponent> SpringArm;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boat") TObjectPtr<UCameraComponent> Camera;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boat") TObjectPtr<UAudioComponent> EngineAudio;
	/** Starter motor cranking loop. */
	UPROPERTY(VisibleAnywhere, Category = "Boat") TObjectPtr<UAudioComponent> StarterAudio;
	/** Electro-hydraulic trim/tilt pump loop (normal run or relief valve at the end stop). */
	UPROPERTY(VisibleAnywhere, Category = "Boat") TObjectPtr<UAudioComponent> TrimAudio;
	/** One-shots (key chime, gear clunk/grind, catch, stop): a small pool so they can overlap. */
	UPROPERTY(VisibleAnywhere, Category = "Boat") TArray<TObjectPtr<UAudioComponent>> OneShotAudio;
	/** Bow spray, wave slap, prop wash / rooster tail and the foam trail. */
	UPROPERTY(VisibleAnywhere, Category = "Boat") TObjectPtr<class UBoatSprayComponent> Spray;

	/** Index into UBoatCatalog. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_BoatIndex, Category = "Boat") int32 BoatIndex = 0;

	UPROPERTY(ReplicatedUsing = OnRep_Loadout) FBoatLoadout Loadout;
	UPROPERTY(ReplicatedUsing = OnRep_CollidesWithBoats) bool bCollidesWithBoats = true;
	/** Controls as driven by the owning player, replicated to everyone else (props, engine sound, wake). */
	UPROPERTY(Replicated) float RepSteer = 0.0f;
	/** Helm state from the owning player, replicated to everyone else (sounds, prop spin, physics on clients). */
	UPROPERTY(Replicated) float RepPower = 0.0f;
	UPROPERTY(ReplicatedUsing = OnRep_Helm) EEngineState EngineState = EEngineState::Off;
	UPROPERTY(ReplicatedUsing = OnRep_Helm) int8 EngagedGear = 0;
	UPROPERTY(Replicated) float TrimPos = 0.3f;
	/** Hydraulic jack plate height now (inches above the transom mount). */
	UPROPERTY(Replicated) float JackLiftIn = 0.0f;
	/** How far the props are out of the water (0 = fully bitten, 1 = blown out) and their depth below the surface (cm). */
	float PropVentilation = 0.0f;
	float PropDepthCm = 30.0f;
	UPROPERTY(Replicated) bool bLanyardOn = true;

	/** Air drag area factor: frontal area (m^2) per metre of beam times hull height above water. */
	UPROPERTY(EditAnywhere, Category = "Boat|Physics") float WindageCoefficient = 0.9f;

	/** Yaw applied to imported boat meshes. Set MeshYawDeg=180 under [/Script/BlueCoast.BoatPawn] in DefaultGame.ini if boats look backwards. */
	UPROPERTY(Config, EditAnywhere, Category = "Boat") float MeshYawDeg = 0.0f;

	/** Used when the boat spec has no EngineSoundPath. Should be a looping engine sound. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boat") TObjectPtr<USoundBase> DefaultEngineSound;

	/** Sea level used when the level has no Water Body. */
	UPROPERTY(EditAnywhere, Category = "Boat|Physics") float FallbackSeaLevelZ = 0.0f;
	/** Fraction of hull height under water at rest. */
	UPROPERTY(EditAnywhere, Category = "Boat|Physics", meta = (ClampMin = "0.05", ClampMax = "0.8")) float DesignDraftFraction = 0.2f;
	UPROPERTY(EditAnywhere, Category = "Boat|Physics", meta = (ClampMin = "0.05", ClampMax = "2.0")) float BuoyancyDampingRatio = 0.55f;
	/** How much more the hull resists sliding sideways than moving forward. */
	UPROPERTY(EditAnywhere, Category = "Boat|Physics") float LateralDragMultiplier = 30.0f;
	UPROPERTY(EditAnywhere, Category = "Boat|Physics", meta = (ClampMin = "2")) int32 PontoonsX = 5;
	UPROPERTY(EditAnywhere, Category = "Boat|Physics", meta = (ClampMin = "2")) int32 PontoonsY = 3;
	/** Propulsive efficiency used to turn engine power into thrust. */
	UPROPERTY(EditAnywhere, Category = "Boat|Physics") float PropEfficiency = 0.55f;
	/** Hull sections along the length for the pressure model (x2 sides, bottom + topside panels). */
	UPROPERTY(EditAnywhere, Category = "Boat|Physics", meta = (ClampMin = "6", ClampMax = "30")) int32 HullSections = 14;
	/** Planing (momentum / 2D+t) model: scale on the Wagner added mass of each section. */
	UPROPERTY(EditAnywhere, Category = "Boat|Physics") float PlaningLiftCoeff = 0.6f;
	/** Longitudinal centre of gravity, as a fraction of length aft of midships (0.2 = 30% of L from the transom). */
	UPROPERTY(EditAnywhere, Category = "Boat|Physics") float LCGAftFraction = 0.2f;
	/** Steering grip of the drive leg (lift per radian of angle of attack). Lower = less twitchy steering. */
	UPROPERTY(EditAnywhere, Category = "Boat|Physics") float SteerLiftSlope = 3.0f;
	/** Impact (slam) pressure coefficient: p = 0.5 rho Cs vn^2. */
	UPROPERTY(EditAnywhere, Category = "Boat|Physics") float SlamCoeff = 0.55f;
	/** Heave damping ratio from wave radiation, at rest. */
	UPROPERTY(EditAnywhere, Category = "Boat|Physics") float HeaveDampingRatio = 0.35f;
	/** Deadrise at the transom, degrees (0 = use the boat type's typical value). */
	UPROPERTY(EditAnywhere, Category = "Boat|Physics") float DeadriseOverrideDeg = 0.0f;

	/** Keyboard throttle lever speed (full range per second). */
	UPROPERTY(EditAnywhere, Category = "Boat|Input") float KeyboardThrottleRate = 0.6f;
	bool bHandThrottle = true;
	float DetentHold = 0.0f;       // lever resting in a detent: a moment's push is needed to move it out
	float LeverMoveIntent = 0.0f;  // which way the lever is being pushed this frame
	float MoveLever(float Dir, float Rate, float Dt);
public:
	/** Control-box lever angle, -1 (full astern) .. 0 (neutral) .. 1 (full ahead). */
	float GetLever() const { return Throttle; }
	bool IsLeverInDetent() const { return DetentHold > 0.0f; }
protected:
	UPROPERTY(EditAnywhere, Category = "Boat|Input") float KeyboardSteerRate = 1.2f;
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
	UPROPERTY(EditAnywhere, Category = "Boat|Input|Wheel") FName WheelKeyButton = TEXT("GenericUSBController_Button4");
	UPROPERTY(EditAnywhere, Category = "Boat|Input|Wheel") FName WheelTrimUpButton = TEXT("GenericUSBController_Button9");
	UPROPERTY(EditAnywhere, Category = "Boat|Input|Wheel") FName WheelTrimDownButton = TEXT("GenericUSBController_Button10");
	UPROPERTY(EditAnywhere, Category = "Boat|Input|Wheel") FName WheelLanyardButton = TEXT("GenericUSBController_Button7");

	/** Trim range speed (fraction of the trim range per second) and tilt speed (slower, bigger rams). */
	UPROPERTY(EditAnywhere, Category = "Boat|Helm") float TrimRate = 0.22f;
	UPROPERTY(EditAnywhere, Category = "Boat|Helm") float TiltRate = 0.14f;
	/** Highest TrimPos (tilt range above 1.0). 1.6 = engine tilted right up for trailering. */
	UPROPERTY(EditAnywhere, Category = "Boat|Helm") float TiltMax = 1.6f;
	/** Power trim won't push into the tilt range above this rpm (real units limit tilt under load). */
	UPROPERTY(EditAnywhere, Category = "Boat|Helm") float TiltMaxRPM = 2200.0f;
	/** Hold the key this long to crank. */
	UPROPERTY(EditAnywhere, Category = "Boat|Helm") float KeyHoldToCrank = 0.35f;

private:
	UFUNCTION() void OnRep_BoatIndex();
	UFUNCTION() void OnRep_Loadout();
	UFUNCTION() void OnRep_CollidesWithBoats();
	UFUNCTION() void OnRep_Helm();
	UFUNCTION(Server, Unreliable) void ServerSendControls(float InPower, float InSteer, float InTrimPos);
	UFUNCTION(Server, Reliable) void ServerSetHelm(EEngineState InState, int8 InGear, bool bInLanyard);
	UFUNCTION(Server, Reliable) void ServerResetBoat();
	UFUNCTION(Server, Unreliable) void ServerSetJack(float InLiftIn);
	UFUNCTION(Server, Reliable) void ServerSwitchBoat(int32 Direction);
	void DoResetBoat();
	void ApplyLoadoutVisuals();
	/** Gives every factory material slot of a mesh a real surface (gloss gelcoat, chrome, glass, vinyl ...). */
	bool ApplySurfaceMaterials(class UStaticMeshComponent* Comp);
public:
	/** Real surfaces (paint, upholstery, decals) on any boat-factory model, coloured by Look. */
	/** Class defaults other systems need (moored boats): sea level without a water body, design draft, model yaw. */
	static float DefaultSeaLevelZ() { return GetDefault<ABoatPawn>()->FallbackSeaLevelZ; }
	static float DefaultDraftFraction() { return GetDefault<ABoatPawn>()->DesignDraftFraction; }
	static float DefaultMeshYaw() { return GetDefault<ABoatPawn>()->MeshYawDeg; }
	static bool ApplySurfacesTo(class UStaticMeshComponent* Comp, const FBoatLoadout& Look, UObject* Outer);
	/** Dresses a static (moored) boat model like a driven one: surfaces, and outboards of the given brand at its
	 *  engine mount. The parts made are attached to Hull and returned in OutParts. */
	static void DressStaticBoat(class UStaticMeshComponent* Hull, const FBoatSpec& Spec, const FBoatLoadout& Look, const FString& Brand,
		AActor* Owner, TArray<class UStaticMeshComponent*>& OutParts);
private:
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
	float BaseWaterZ(const FVector& WorldPos) const; // ocean surface without boat wakes
	void SnapToWater();

	void UpdateControls(float Dt);
	/** Owner only: key/start logic, gear engagement (clunk / grind), trim and tilt. */
	void UpdateHelm(float Dt);
	/** Everyone: starter/trim/engine loop sounds follow the (replicated) helm state. */
	void UpdateHelmAudio(float Dt);
	void SetEngineState(EEngineState NewState);
	/** Sounds and rpm effects of a helm change (local, replicated or received by the server). */
	void OnHelmChanged(EEngineState OldState, int32 OldGear);
	void SetEngagedGear(int32 NewGear);
	void ShowHelmMessage(const FString& Msg);
	void PlayOneShot(USoundBase* Sound, float Volume = 1.0f);
	void SendHelm();
	void LoadSounds();
	void ApplyAudioAttenuation(UAudioComponent* Comp, float FalloffCm) const;
	void UpdateEngine(float Dt);
	void ApplyBuoyancy();
	void ApplyHydrodynamics();
	/** Running aground: the hull meets the sea floor / beach (ABlueCoastTerrain heights): pushed up, with heavy friction. */
	void ApplyGrounding();
	TWeakObjectPtr<class ABlueCoastTerrain> TerrainRef;
	void ApplyThrust();
	void UpdateCamera(float Dt);
	void UpdateAudio();
	struct FEngineVoice MakeEngineVoice();
	UPROPERTY(Transient) TObjectPtr<class UEngineSynthWave> EngineSynth;
	int32 EngineSynthModel = INDEX_NONE;
	bool bSynthLowDetail = false;   // engine voice built in the cheaper mode (not the player's boat)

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
	void OnKeyPressed(const FInputActionValue& V);
	void OnKeyReleased(const FInputActionValue& V);
	void OnTrim(const FInputActionValue& V);
	void OnTrimDone(const FInputActionValue& V);
	void OnShiftForward(const FInputActionValue& V);
	void OnShiftNeutral(const FInputActionValue& V);
	void OnShiftReverse(const FInputActionValue& V);
	void OnLanyard(const FInputActionValue& V);
	void RequestGear(int32 Gear);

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
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Key;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Trim;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Jack;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_ShiftFwd;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_ShiftNeutral;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_ShiftRev;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Lanyard;

	// Helm sounds (imported by setup_world.py from Content/Audio/Source)
	UPROPERTY(Transient) TObjectPtr<USoundBase> SndKeyOn;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SndStarterEngage;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SndStarterLoop;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SndCatch;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SndStop;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SndTrimStart;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SndTrimLoop;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SndTrimRelief;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SndClunk;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SndNeutral;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SndGrind;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SndLanyard;

	UPROPERTY() TObjectPtr<UStaticMesh> PlaceholderMesh;

	TWeakObjectPtr<UWaterBodyComponent> WaterBody;

	FBoatSpec Spec;
	FBoatTuning Tuning;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> PropComps;
	/** Separate outboard models (when the hull has a SOCKET_Engine): they trim, tilt and steer; props ride on them. */
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> EngineComps;
public:
	/** fitted outboard meshes (empty for inboards, sterndrives and jets); origin at the bracket bolt line */
	const TArray<TObjectPtr<UStaticMeshComponent>>& GetOutboardComps() const { return EngineComps; }
private:
	void UpdateEngines();
	float PropAngle = 0.0f;
	int32 PropsPerEngine = 1;
	// first-person head motion
	FVector PrevVelocity = FVector::ZeroVector;
	FVector HeadOffset = FVector::ZeroVector;
	FVector SmoothAccel = FVector::ZeroVector;
	/** After spawning, once the land heights are loaded: move to open water if the spot is aground. */
	bool bSpawnChecked = false;
	// AI skipper
	bool bAIDriven = false;
	FVector AITarget = FVector::ZeroVector;
	bool bAIHasTarget = false;
	float AICruise = 0.6f;
	float AIStuck = 0.0f;
	float AIReverse = 0.0f;
	float AIThink = 0.0f;
	float AISteerWant = 0.0f;
	float AIPowerWant = 0.0f;
	void UpdateAI(float Dt);
	bool AIPickTarget();
	bool AIWaterClear(const FVector2D& From, const FVector2D& Dir, float Dist) const;
	float SpawnCheckTime = 0.0f;
	void EnsureAfloat(float Dt);
	float MouseLookSens = 1.0f, StickLookSens = 1.0f, StickDeadzone = 0.15f, CameraSmoothing = 1.0f;
	float ChaseDistance = 1.0f, ChaseHeight = 1.0f, ChaseTurnSwing = 0.4f, HelmHeadMotion = 0.6f, HelmHorizonLock = 0.5f;
	bool bInvertMouseY = false, bInvertStickY = false, bMouseLookHold = false;
	FVector HalfExtent = FVector(350.0, 125.0, 65.0); // cm, body-local
	TArray<FVector> Pontoons; // local space (legacy, unused by the pressure model)

	using FHullPanel = FBoatHullPanel;
	TArray<FHullPanel> HullPanels;
	TArray<FVector> HullSamples;        // body-local XY points where the water height is read each tick
	TArray<float> SampleWaterZs;
	TArray<float> PanelWetArea;
	TArray<float> PanelDepth;
	float RestDraftCm = 30.0f;          // keel depth at rest, from the hull volume
	float BottomAreaM2 = 10.0f;
	float WaterplaneAreaM2 = 10.0f;
	float HeaveDampPerArea = 1.0f;      // linear radiation damping, m/s units (x rho x area = N s/m)
	float ExtraDragCoeff = 0.0f;        // appendage + calibration drag, N per (m/s)^2
	float FrictionScale = 1.0f;
	float DisplacedVolumeM3 = 0.0f;
	float SectionLengthCm = 50.0f;
	TArray<float> PanelMomentum;        // added mass per length x normal velocity, per bottom panel
	TArray<float> PanelFlowU;
	FVector CoMOffsetCm = FVector::ZeroVector;
	float ComputeHullVolume(float WaterLocalZ) const;
	/** Added mass per unit length (kg/m) of one side of a planing section with the keel DepthM under water. */
	float SectionAddedMass(const FHullPanel& P, float KeelDepthM) const;
	/** Tows this hull at the rated top speed in a 2D (heave + pitch) simulation of the same pressure model, and sizes
	 *  the friction scale / appendage drag so it reaches its rated top speed. */
	void CalibrateDrag(float TopSpeedMps);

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

	// Helm
	float Power = 0.0f;            // 0..1 engine power demand
	int32 RequestedGear = 0;       // gear the lever / buttons ask for
	bool bManualGears = false;
	/** This machine's Settings volumes (master x engine), with a base mix level so boats are not deafening. */
	float VolumeScale(bool bEngine) const;
	float ShiftDelay = 0.0f;       // > 0 while the dogs are grinding instead of engaging
	bool bKeyHeld = false;
	float KeyHeldTime = 0.0f;
	bool bKeyCranked = false;      // this key press turned into a crank (so release isn't a tap)
	float CrankTime = 0.0f;
	float CrankNeeded = 1.0f;      // seconds of cranking this start needs (varies a little)
	float CatchFlare = 0.0f;       // rpm flare just after the engine catches (1 -> 0)
	float FlareExcess = 1.1f;      // flare peak above idle, as a fraction of idle (per engine type)
	float FlareRate = 1.6f;        // how fast the flare dies away (1/s)
	float WarmIdle = 0.0f;         // cold-start fast idle, fraction of idle, decaying to 0 as the engine warms
	float WarmExtra = 0.0f;
	float WarmRate = 0.04f;
	float LastStopTime = -1.0f;
	int32 StepHeldDir = 0;         // hand throttle: the direction being pressed, for step-and-repeat
	float StepRepeat = 0.0f;
	void StepThrottle(int32 Dir);
	float CrankRPM = 250.0f;       // starter speed for this motor (SetupCrankProfile)
	float CrankPhase = 0.0f;       // compression rhythm of the starter whir
	void SetupCrankProfile();
	/** Start-up behaviour of this engine: how high it flares when it catches, how fast it settles, its fast idle. */
	void SetupStartProfile();
	float TrimInput = 0.0f;        // -1 down, 0, 1 up (held)
	bool bTrimAtStop = false;      // pump running against an end stop (relief valve)
	float TrimSoundHold = 0.0f;
	float PrevTrimPos = 0.3f;
	FString HelmMessage;
	float HelmMessageTime = 0.0f;
	float PrevSentTrim = 0.3f;
	EEngineState PrevRepState = EEngineState::Off;
	int8 PrevRepGear = 0;
	int32 NextOneShot = 0;
	float RunFade = 0.0f;          // engine loop fade in on catch / out on stop
	float PorpoisePhase = 0.0f;
	float HullDeadriseDeg = 20.0f;
	float RunningTrimDeg = 0.0f;
	float PorpoiseLimitDeg = 90.0f;
	float ChineWalk = 0.0f;
	float LastAccelG = 1.0f;
	FVector TelemetryPrevVel = FVector::ZeroVector;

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
	// orbit / photo / cinematic cameras
	float OrbitDistance = 0.0f;
	bool bPhotoPaused = false;
	float CineTimer = 0.0f;
	int32 CineShot = 0;
	FVector CineAnchor = FVector::ZeroVector;
	float ChaseYawLead = 0.0f;
	// captain figure at the helm
	UPROPERTY(Transient) TObjectPtr<USceneComponent> Captain;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> CaptainArms;
	FVector CaptainPrevVel = FVector::ZeroVector;
	FVector CaptainLean = FVector::ZeroVector;
	bool bShowCaptain = true;
	float JackInput = 0.0f;
	float LastSentJack = -1.0f;
	TArray<FVector> EngineBaseLoc;
	float EngineBuiltJack = 0.0f;
	void OnJack(const FInputActionValue& V);
	void OnJackDone(const FInputActionValue& V);
	void BuildCaptain();
	void UpdateCaptain(float Dt);
	// working helm: gauge needles, steering wheel and throttle levers (sockets from the boat model)
	struct FHelmNeedle
	{
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		FName Kind;
		FVector Centre, N, U;
		float Length = 4.0f;
		float Value = 0.0f; // 0..1 of the sweep, smoothed
	};
	TArray<FHelmNeedle> HelmNeedles;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> HelmWheel;
	FVector HelmWheelN = FVector::ZeroVector, HelmWheelU = FVector::ZeroVector;
	struct FHelmLever
	{
		TWeakObjectPtr<UStaticMeshComponent> Shaft;
		TWeakObjectPtr<UStaticMeshComponent> Knob;
		FVector Pivot, Dir;
		float Length = 20.0f;
	};
	TArray<FHelmLever> HelmLevers;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> HelmParts;
	TWeakObjectPtr<UStaticMesh> HelmBuiltFor;
	float EngineTempC = 20.0f;
	float FuelLevel = 0.85f;
	void BuildHelmDetail();
	void UpdateHelmDetail(float Dt);
	// controller rumble
	bool bRumble = true;
	float RumbleStrength = 1.0f;
	float RumbleTimer = 0.0f;
	float SlamRumble = 0.0f;
	FVector RumblePrevVel = FVector::ZeroVector;
	void UpdateRumble(float Dt);
	bool bWheelFF = true;
	float WheelFFStrength = 1.0f;
	bool bInvertWheelFF = false;
	void UpdateWheelFF(float Dt);
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Zoom;
	UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Photo;
	void OnZoom(const FInputActionValue& V);
	void OnPhoto(const FInputActionValue& V);
	float LastSentPower = 0.0f;
	float LastSentSteer = 0.0f;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> HullMID;
};
