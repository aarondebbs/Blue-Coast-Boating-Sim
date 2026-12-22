#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Styling/SlateBrush.h"
#include "Engine/Texture2D.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "BlueCoastTypes.h"

class UBlueCoastGameInstance;
class ABlueCoastPlayerController;
class SWidgetSwitcher;
class SEditableTextBox;
class SBox;

/** Full-screen loading screen shown by the MoviePlayer while a map loads. */
class BLUECOAST_API SBlueCoastLoadingScreen : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SBlueCoastLoadingScreen) {}
		SLATE_ARGUMENT(FString, Status)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	FText GetTip() const;
	double Elapsed() const { return FPlatformTime::Seconds() - StartTime; }
	TArray<FText> Tips;
	/** Splash pictures (Content/Splash/*.png, staged as loose files), slowly panned and zoomed. */
	TArray<TSharedPtr<struct FSlateBrush>> Slides;
	double StartTime = 0.0;
};

/** Shared widgets/styles for the menus. */
namespace BlueCoastUI
{
	FSlateFontInfo Font(int32 Size, bool bBold = false);
	TSharedRef<SWidget> Title(const FText& Text);
	TSharedRef<SWidget> MenuButton(const FText& Text, FOnClicked OnClicked);
	TSharedRef<SWidget> FloatRow(const FText& Label, TAttribute<float> Value, TFunction<void(float)> OnChanged, float Min, float Max, float Step, const FText& Suffix);
	TSharedRef<SWidget> IntRow(const FText& Label, TAttribute<int32> Value, TFunction<void(int32)> OnChanged, int32 Min, int32 Max);
	TSharedRef<SWidget> BoolRow(const FText& Label, TAttribute<bool> Value, TFunction<void(bool)> OnChanged);
	TSharedRef<SWidget> CycleRow(const FText& Label, TAttribute<FText> Value, FOnClicked OnPrev, FOnClicked OnNext);
	TSharedRef<SWidget> TextRow(const FText& Label, const FString& Initial, TFunction<void(const FString&)> OnCommitted, TSharedPtr<SEditableTextBox>* OutBox = nullptr);
	/** Big menu tile (title + one line), highlighted when focused by gamepad or mouse. */
	TSharedRef<SWidget> Tile(const FText& Title, const FText& Desc, FOnClicked OnClicked);
	FText WeatherName(EWeatherPreset W);
	/** Gives gamepad/keyboard focus to the first focusable widget inside Root, after it is on screen. */
	void FocusFirstIn(TSharedRef<SWidget> Owner, TSharedPtr<SWidget> Root);
}

/**
 * Main menu: Free Roam (offline), Host Server (server settings incl. weather/wind/waves/time), Join (IP),
 * Garage (pick the boat you bring), Settings (graphics/audio/controls/wheel), Quit.
 * Full-screen scene: the garage studio with your boat on the turntable behind big tiles. Gamepad: D-pad/stick move, A select, B back.
 */
class BLUECOAST_API SBlueCoastMainMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SBlueCoastMainMenu) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UBlueCoastGameInstance>, GameInstance)
		SLATE_ARGUMENT(TWeakObjectPtr<ABlueCoastPlayerController>, Controller)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;

private:
	TSharedRef<SWidget> BuildHome();
	TSharedRef<SWidget> BuildHost(bool bOffline);
	TSharedRef<SWidget> BuildJoin();
	TSharedRef<SWidget> BuildGarage();
	FReply Show(int32 Page);

	TWeakObjectPtr<UBlueCoastGameInstance> GI;
	TWeakObjectPtr<ABlueCoastPlayerController> PC;
	TSharedPtr<SWidgetSwitcher> Switcher;
	TArray<TSharedPtr<SWidget>> Pages;
	FString JoinAddress;
	/** Animation clocks (Slate time): when the menu opened and when the current page was shown. */
	double OpenedAt = 0.0;
	double ShownAt = 0.0;
};

/**
 * Garage editor (main menu and pause menu): pick, add, copy, delete and customise boats.
 * Base hull, custom length, engine count and power, gear ratio, propeller (blades, diameter, pitch, cup), jack plate,
 * colours. Live stats show the estimated top speed/rpm, prop match and capacity-plate warning.
 */
class BLUECOAST_API SBlueCoastGarage : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SBlueCoastGarage) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UBlueCoastGameInstance>, GameInstance)
		/** The local controller: turns the studio turntable; in game also "Take this boat out". */
		SLATE_ARGUMENT(TWeakObjectPtr<ABlueCoastPlayerController>, Controller)
		SLATE_ARGUMENT(bool, InGame)
		/** In game: true = at a dockyard (every mod), false = quick changes from the pause menu (boat and paint). */
		SLATE_ARGUMENT(bool, Dockyard)
		SLATE_ARGUMENT(FString, DockyardName)
		SLATE_EVENT(FOnClicked, OnBack)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;

private:
	void Rebuild();
	void SetTab(int32 NewTab);
	TSharedRef<SWidget> BuildTab();
	TSharedRef<SWidget> BuildStats();
	TSharedRef<SWidget> BuildContent();
	FBoatLoadout* Sel() const;

	TWeakObjectPtr<UBlueCoastGameInstance> GI;
	TWeakObjectPtr<ABlueCoastPlayerController> PC;
	FOnClicked OnBack;
	TSharedPtr<SBox> Host;
	TSharedPtr<SBox> TabHost;
	int32 Tab = 0;
	bool bInGame = false;
	bool bDockyard = false;
	FString DockyardName;
	bool IsLocked(int32 InTab) const { return bInGame && !bDockyard && InTab >= 2; }
};

/** Settings page (used by main and pause menus). */
class BLUECOAST_API SBlueCoastSettings : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SBlueCoastSettings) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UBlueCoastGameInstance>, GameInstance)
		SLATE_EVENT(FOnClicked, OnBack)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	TWeakObjectPtr<UBlueCoastGameInstance> GI;
};

/** Environment editor: weather, wind, waves, time. Used for server settings and live by the host in the pause menu. */
class BLUECOAST_API SBlueCoastEnvironment : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SBlueCoastEnvironment) {}
		SLATE_ARGUMENT(FBlueCoastEnvironment*, Env)
		SLATE_EVENT(FSimpleDelegate, OnChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	FBlueCoastEnvironment* Env = nullptr;
	FSimpleDelegate OnChanged;
};

/** In-game pause menu: Resume, Garage swap, Environment (host only, live), Settings, Players, Leave. */
class BLUECOAST_API SBlueCoastPauseMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SBlueCoastPauseMenu) : _StartPage(0) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UBlueCoastGameInstance>, GameInstance)
		SLATE_ARGUMENT(TWeakObjectPtr<ABlueCoastPlayerController>, Controller)
		/** 0 = menu, 5 = map */
		SLATE_ARGUMENT(int32, StartPage)
		/** Opened at a dockyard: the garage page has every mod unlocked. */
		SLATE_ARGUMENT(bool, Dockyard)
		SLATE_ARGUMENT(FString, DockyardName)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;

private:
	FReply Show(int32 Page);
	TWeakObjectPtr<UBlueCoastGameInstance> GI;
	TWeakObjectPtr<ABlueCoastPlayerController> PC;
	TSharedPtr<SWidgetSwitcher> Switcher;
	TArray<TSharedPtr<SWidget>> Pages;
	bool bOpenedOnMap = false;
	bool bOpenedAtDockyard = false;
	FBlueCoastEnvironment LiveEnv;
};

/**
 * Full-screen chart of the whole coast: ports, marinas, beaches, slipways, fuel, hangouts; you and other players.
 * Gamepad: left stick / D-pad pan, LT RT zoom, A set waypoint (snaps to the nearest place), X clear.
 * Mouse: drag to pan, wheel to zoom, click to set a waypoint. Keyboard: arrows, +/- (or PgUp/PgDn), Enter, Delete.
 */
class BLUECOAST_API SBlueCoastMap : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SBlueCoastMap) {}
		SLATE_ARGUMENT(TWeakObjectPtr<ABlueCoastPlayerController>, Controller)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(900.0, 900.0); }
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual void Tick(const FGeometry& Geometry, const double CurrentTime, const float DeltaTime) override;
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply OnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FNavigationReply OnNavigation(const FGeometry& Geometry, const FNavigationEvent& Event) override;
	virtual FReply OnAnalogValueChanged(const FGeometry& Geometry, const FAnalogInputEvent& Event) override;
	virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void OnFocusLost(const FFocusEvent& InFocusEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& Event) override;

private:
	/** Map square inside the widget: origin and side, in local units. */
	void MapRect(const FGeometry& G, FVector2D& Origin, float& Side) const;
	FVector2D ChartToLocal(const FVector2D& Chart, const FVector2D& Origin, float Side) const;
	FVector2D LocalToChart(const FVector2D& Local, const FVector2D& Origin, float Side) const;
	int32 NearestPlace(const FVector2D& Chart, float MaxChartDist) const;
	void SetWaypointAt(const FVector2D& Chart);
	void Clamp();

	TWeakObjectPtr<ABlueCoastPlayerController> PC;
	TSharedPtr<FSlateBrush> ChartBrush;
	mutable FSlateBrush PaintBrush;
	/** The chart as a real texture (a Slate file brush with a UV region drew plain white). */
	TStrongObjectPtr<class UTexture2D> ChartTexture;
	struct FPlace { FString Name; FString Type; FVector World; FVector2D Chart; };
	TArray<FPlace> Places;
	FVector2D Center = FVector2D(0.5, 0.5);
	float Zoom = 1.0f;          // fraction of the chart visible across the map square
	FVector2D Pan = FVector2D::ZeroVector;   // stick / keys, chart fractions per second (scaled by zoom)
	float ZoomRate = 0.0f;
	bool bDragging = false;
	bool bDragMoved = false;
	FVector2D LastMouse = FVector2D::ZeroVector;
	FVector2D Hover = FVector2D(0.5, 0.5); // chart point under the mouse / centre crosshair
	bool bMouseHover = false;
};
