#pragma once
/*
 * Copyright 2010-2016 OpenXcom Developers.
 *
 * This file is part of OpenXcom.
 *
 * OpenXcom is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * OpenXcom is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with OpenXcom.  If not, see <http://www.gnu.org/licenses/>.
 */
#include "../Engine/InteractiveSurface.h"
#include "../Engine/Options.h"
#include "../Engine/Collections.h"
#include "../Engine/RNG.h"
#include "../Mod/MapData.h"
#include "Position.h"
#include "../FirstPerson/ProjectileCamera.h"
#include "Particle.h"
#include <vector>
#include <functional>
#include <string>

namespace OpenXcom
{

class SavedBattleGame;
class Surface;
class SurfaceSet;
class BattleUnit;
class Projectile;
class RuleItem;
class BattleItem;
class Explosion;
class BattlescapeMessage;
class Camera;
class Timer;
class Text;
class Tile;
class UnitSprite;

enum CursorType { CT_NONE, CT_NORMAL, CT_AIM, CT_PSI, CT_WAYPOINT, CT_THROW };
enum TilePart : int;

/**
 * Helper class that returns all important data about the unit movement
 */
/// (OpenXcom3D) A round (or a thrown item) that has landed (see Map::noteShotLanded), for the first-person views.
/// (gun: the weapon that fired it, only ever compared, never read: it may be gone by then)
struct LandedShot { const Projectile *projectile; Position end, origin; bool thrown, partner; const RuleItem *ammo, *weapon; const BattleItem *gun; };

struct UnitWalkingOffset
{
	Position ScreenOffset;
	int NormalizedMovePhase;
	int TerrainLevelOffset;
};

/**
 * Interactive map of the battlescape.
 */
class Map : public InteractiveSurface
{
public:
	enum class SparkType { Entry, Exit, Breach, Puncture };
	// Short flashes never enter the explosion queue or move the camera.
	static constexpr Uint32 SparkFrameMs = 32;
	struct Spark
	{
		Position point, travel;
		Uint32 start = 0;
		static constexpr int WallFrames = 6;
		int frame = WallFrames; // inactive until the first contact
		SparkType type = SparkType::Entry;
		int dx = 0, dy = 0; // exit direction in eighths of a screen pixel
		int duration() const { return type == SparkType::Entry ? 4 : WallFrames; }
		void draw(Surface *surface, Position pos) const;
		bool active() const { return frame < duration(); }
	};
	static constexpr int MaxSparks = 16;
	const auto &piercingSparks() const { return _sparks; }
private:
	Surface *_maskTarget = nullptr; // (OpenXcom3D: see setMaskTarget)
	bool _maskItems = false;
	std::vector<Uint32> _overlayKeys; std::vector<Uint8> _overlayShadow; // (3DIso research: see overlayKeys)
	Surface *_overlayTarget = nullptr; // (3DIso research: see setOverlayTarget; drawn as _maskPass 3)
	bool _ownPictureHidden = false, _ownPictureStale = false; // (3DIso: see setOwnPictureHidden)
	bool _overlayNoShots = false, _overlayNoSmoke = false, _overlayNoMarks = false, _overlayNoItems = false;
	Uint8 _mapIconColors[8] = {};
	bool _arrowShown = false; int _arrowAt[2] = { 0, 0 }; // (3DIso: see getSelectedArrow) // (3DIso research: see setOverlayLeaves: marks the cursor, the path, the items, the selected unit's arrow)
	std::function<void(int&, int&)> _selectorTransform; // (3DIso research: see setSelectorTransform)
	int _maskPass = 0;              // (OpenXcom3D: drawing the mask: 1 with items, 2 without)
	bool _hiddenMovementShown = false; // (OpenXcom3D: see showsHiddenMovement)
	// (OpenXcom3D: the hidden movement screen eased in and out, see draw)
	Uint32 _seenUntil = 0, _hiddenShareTick = 0;
	const BattleUnit *_seenActor = nullptr;
	Position _seenCamera; // (OpenXcom3D: where the camera was when it was last seen, its level in z; see draw)
	double _hiddenShare = -1.0;
	bool _mapKept = false, _hiddenVeilShown = false;
	Surface *_hiddenVeil = nullptr;
	void drawHiddenVeil();
	/// (OpenXcom3D) Is anything of the aliens' turn in sight now (see draw)?
	bool seenInAliensTurn() const;
	static const int SCROLL_INTERVAL = 15;
	static const int FADE_INTERVAL = 23;
	static const int NIGHT_VISION_SHADE = 4;
	static const int NIGHT_VISION_MAX_SHADE = 8;
	static const int BULLET_SPRITES = 35;
	/// The misses flying on after their shot (see moveStrays) take a step this often, in ms, as a shot does.
	static const Uint32 StrayStepTime = 1000 / 60;
	Timer *_scrollMouseTimer, *_scrollKeyTimer, *_obstacleTimer;
	Timer *_fadeTimer;
	int _fadeShade;
	bool _nightVisionOn;
	int _debugVisionMode;
	int _nvColor;
	std::function<int(const Position&)> _soundListener;
	bool _nightVisionHoldBlocked = false; // the first-person view has the key for something else
	Spark _sparks[MaxSparks];
	int _nextSpark = 0;
	void drawWall(Surface *surface, Tile *tile, Position origin, TilePart face, int obstacleShade, bool half);
	Game *_game;
	SavedBattleGame *_save;
	bool _isTFTD;
	Surface *_arrow;
	Surface *_stunIndicator, *_woundIndicator, *_burnIndicator, *_shockIndicator;
	bool _anyIndicator, _isAltPressed, _isCtrlPressed;
	int _spriteWidth, _spriteHeight;
	int _selectorX, _selectorY;
	int _mouseX, _mouseY;
	CursorType _cursorType;
	int _cursorSize;
	const RuleItem *_cacheWeapon = nullptr, *_cacheDamage = nullptr;
	bool _cacheDamageKnown = false;
	const BattleUnit *_cacheShooter = nullptr;
	bool _cacheIsCtrlPressed;
	Position _cacheCursorPosition;
	int _cacheHasLOS; // -1 = unknown, 0 = no LOS, 1 = has LOS
	int _animFrame;
	Projectile *_projectile;
	Projectile *_partnerProjectile = nullptr; // dual wield (first-person view): the other gun's round
	std::vector<Projectile*> _pellets; // a shotgun's pellets flying beside the projectile (first-person view, "Shotgun pellets in flight")
	bool _projectileLanded = false; // the projectile has landed while the rest of its shot still flies (first-person view, "Each pellet on its own")
	std::vector<Projectile*> _strays; // misses of a shot that ended, flying on to the map's edge only to be seen (owned here)
	/// How many landed rounds are kept for the views to read (they read them every frame).
	static const size_t LandedShotsKept = 64;
	std::vector<LandedShot> _landedShots; // the last LandedShotsKept that landed, oldest first
	Uint64 _landedShotsTotal = 0;         // how many have landed in all
	// Visual-only misses advance on the render clock. Copying the seed consumes no roll.
	RNG::RandomState _strayVapor{RNG::getSeed()};
	// The last discharge is shared by the main view and all helmet cameras.
	int _firingUnit = -1;
	Uint32 _firedAt = 0;
	Uint32 _straysMoved = 0;          // when they last moved
	bool _followProjectile;
	ProjectileCamera _projectileCamera;
	bool _projectileInFOV;
	std::list<Explosion *> _explosions;
	std::vector<std::vector<Particle>> _vaporParticlesInit;
	std::vector<std::vector<Particle>> _vaporParticles;
	bool _explosionInFOV, _launch;
	BattlescapeMessage *_message;
	Camera *_camera;
	int _visibleMapHeight;
	std::vector<Position> _waypoints;
	bool _unitDying, _smoothCamera, _smoothingEngaged, _flashScreen;
	int _bgColor;
	Text *_txtAccuracy;
	SurfaceSet *_projectileSet;

	void drawUnit(UnitSprite &unitSprite, Tile *unitTile, Tile *currTile, Position tileScreenPosition, bool topLayer, BattleUnit* movingUnit = nullptr);
	void drawTerrain(Surface *surface);
	int getTerrainLevel(const Position& pos, int size) const;
	int getWallShade(TilePart part, Tile* tileFrot);
	int _iconHeight, _iconWidth, _messageColor;
	int _hostileBarColor, _neutralBarColor, _borderBarColor;
	const std::vector<Uint8> *_transparencies;
	bool _showObstacles;
public:
	/// Creates a new map at the specified position and size.
	Map(Game* game, int width, int height, int x, int y, int visibleMapHeight);
	/// Cleans up the map.
	~Map();
	/// Initializes the map.
	void init();
	/// Handles timers.
	void think() override;
	/// Draws the surface.
	void draw() override;
	void refreshAIProgress(int progress);
	/// Sets the palette.
	void setPalette(const SDL_Color *colors, int firstcolor = 0, int ncolors = 256) override;
	void refreshHiddenMovementBackground();
	/// Special handling for mouse press.
	void mousePress(Action *action, State *state) override;
	/// Special handling for mouse release.
	void mouseRelease(Action *action, State *state) override;
	/// Special handling for mouse over
	void mouseOver(Action *action, State *state) override;
	/// Special handling for key presses.
	void keyboardPress(Action *action, State *state) override;
	/// Special handling for key releases.
	void keyboardRelease(Action *action, State *state) override;
	/// Rotates the tile frames 0-7
	void animate(bool redraw);
	/// Sets the battlescape selector position relative to mouse position.
	void setSelectorPosition(int mx, int my);
	/// OpenXcom3D: sets the selector to a point and keeps it as the mouse's place (see refreshSelectorPosition): OXCE's drag scroll's cursor.
	void keepSelectorAt(int mx, int my) { _mouseX = mx; _mouseY = my; setSelectorPosition(mx, my); }
	/// Gets the currently selected position.
	void getSelectorPosition(Position *pos) const;
	/// Calculates the offset of a soldier, when it is walking in the middle of 2 tiles.
	UnitWalkingOffset calculateWalkingOffset(const BattleUnit *unit) const;
	/// Sets the 3D cursor type.
	void setCursorType(CursorType type, int size = 1);
	/// Gets the 3D cursor type.
	CursorType getCursorType() const;

	/// Sets projectile.
	void setProjectile(Projectile *projectile);
	/// Gets projectile.
	Projectile *getProjectile() const;
	/// Dual wield (first-person view): the other gun's round, flying beside the projectile.
	void setPartnerProjectile(Projectile *projectile) { _partnerProjectile = projectile; }
	Projectile *getPartnerProjectile() const { return _partnerProjectile; }
	/// A shotgun's pellets in flight (first-person view): flying beside the projectile, owned by its state.
	void clearPellets() { _pellets.clear(); }
	void addPellet(Projectile *round) { _pellets.push_back(round); }
	const std::vector<Projectile*> &getPellets() const { return _pellets; }
	/// The projectile landed before the rest of its shot (first-person view, "Each pellet on its own"):
	/// no longer drawn, though its shot goes on. A new projectile is flying again.
	void setProjectileLanded(bool landed) { _projectileLanded = landed; }
	bool isProjectileLanded() const { return _projectileLanded; }
	/// Takes over the misses still flying when their shot ended (first-person view, "Each pellet on
	/// its own"): they fly on to the map's edge, only to be seen.
	void addStrays(const std::vector<Projectile*> &strays);
	/// Moves those misses on by the time passed, as a shot moves; drops those at the map's edge.
	void moveStrays();
	const std::vector<Projectile*> &getStrays() const { return _strays; }
	/// Notes a round (the projectile, or the other gun's, partner) landing, for the first-person views.
	void noteShotLanded(const Projectile *projectile, bool partner);
	/// One visual cue per discharge, irrespective of how many pellets fly.
	void noteDischarge(int id) { _firingUnit = id; _firedAt = SDL_GetTicks(); }
	Uint32 dischargeAge(int id, Uint32 now) const { return id == _firingUnit ? now - _firedAt : ~Uint32(0); }
	/// The rounds that landed lately (the last LandedShotsKept, oldest first), and how many have landed in all.
	const std::vector<LandedShot> &getLandedShots() const { return _landedShots; }
	Uint64 getLandedShotsTotal() const { return _landedShotsTotal; }
	/// Sets follow projectile flag.
	void setFollowProjectile(bool followProjectile) { _followProjectile = followProjectile; }
	/// Gets follow projectile flag.
	bool getFollowProjectile() const { return _followProjectile && !_projectileCamera.steady(); }
	ProjectileCamera &projectileCamera() { return _projectileCamera; }
	/// Add a hit animation, including rounds that land early in a volley.
	void addHitAnimation(Explosion *hit);
	/// Test the actual viewport of the active isometric renderer. True for a live correction.
	bool updateProjectileCamera(const std::function<bool(const Position &)> &inView, bool zoom = false);
	void finishProjectileCamera();
	/// 3DIso (research): the shot in flight is in sight (the map draws it).
	bool isProjectileInFOV() const { return _projectileInFOV; }
	/// One OXCE targeting readout for the map overlay and the projected 3DIso cursor.
	struct CursorInfo { std::string text; Uint8 color; bool outOfRange = false; };
	CursorInfo getCursorInfo(CursorType cursor, Tile *tile);
	/// Project just this turn's scanner contacts onto the selected level in either map view.
	void forEachScannerContact(const std::function<void(const Position &, int)> &draw) const;
	/// Gets alt pressed flag.
	bool isAltPressed() const { return _isAltPressed; }
	/// Gets ctrl pressed flag.
	bool isCtrlPressed() const { return _isCtrlPressed; }
	/// Add new vapor particle.
	void addVaporParticle(Position pos, Particle particle);
	/// Small hits in a volley can be on opposite sides of the visibility boundary.
	bool isImpactVisible(const Explosion *effect) const;
	/// Queue a visible entry or exit flash. Returns false outside squad sight.
	bool addPiercingSpark(Position point, SparkType type, Position travel = {});
	/// Get all vapor for tile.
	Collections::Range<const Particle*> getVaporParticle(const Tile* tile, int topLayer) const;
	/// Gets explosion set.
	std::list<Explosion*> *getExplosions();

	/// Gets the pointer to the camera.
	Camera *getCamera();
	/// Mouse-scrolls the camera.
	void scrollMouse();
	/// Keyboard-scrolls the camera.
	void scrollKey();
	/// fades in/out
	void fadeShade();
	/// Get waypoints vector.
	std::vector<Position> *getWaypoints();
	/// Set mouse-buttons' pressed state.
	void setButtonsPressed(Uint8 button, bool pressed);
	/// Sets the unitDying flag.
	void setUnitDying(bool flag);
	/// Refreshes the battlescape selector after scrolling.
	void refreshSelectorPosition();
	/// Special handling for updating map height.
	void setHeight(int height) override;
	/// Special handling for updating map width.
	void setWidth(int width) override;
	/// Get the vertical position of the hidden movement screen.
	int getMessageY() const;
	/// Get the icon height.
	int getIconHeight() const;
	/// Get the icon width.
	int getIconWidth() const;
	/// Convert a map position to a sound angle.
	int getSoundAngle(const Position& pos) const;
	/// Lets another camera (the first-person view) be the listener that sounds are panned for; empty = the map's camera.
	/// The listener may pack a distance into the angle (see Sound::packDistance), for sounds fading with distance.
	void setSoundListener(std::function<int(const Position&)> listener) { _soundListener = std::move(listener); }
	/// Lets the first-person view use the night vision hold key for something else (jumping).
	void setNightVisionHoldBlocked(bool blocked) { _nightVisionHoldBlocked = blocked; }
	/// Reset the camera smoothing bool.
	void resetCameraSmoothing();
	/// Set whether the screen should "flash" or not.
	void setBlastFlash(bool flash);
	/// Check if the screen is flashing this.
	bool getBlastFlash() const;
	/// Modify shade for fading
	int reShade(Tile *tile) const;
	/// 3DIso (research): where the map draws a unit, from its tile's place (the walk and the terrain level: calculateWalkingOffset).
	Position unitScreenOffset(BattleUnit *unit) { return calculateWalkingOffset(unit).ScreenOffset; }
	/// 3DIso (research): the shade the map draws a wall of a tile with.
	int wallShadeOf(TilePart part, Tile *tile) { return getWallShade(part, tile); }
	int reShadeMinimap(int maxShade) const;
	/// toggle the night-vision mode
	void enableNightVision();
	void toggleNightVision();
	/// Gets the night vision colour group (+1) while it's on, else 0.
	int getNightVisionColor() const { return _nvColor; }
	/// (OpenXcom3D) Draws, each time the map is drawn, its units, items and effects alone onto this surface too (no terrain,
	/// no smoke; items or not): what of the map's picture is them (the Live command feed's thermal and enhanced night
	/// vision). Null: not.
	void setMaskTarget(Surface *target, bool items) { _maskTarget = target; _maskItems = items; }
	/// 3DIso (research): a surface the map also draws its overlays alone into, each frame (the cursor, the arrows, the path, shots, explosions; no terrain, units, items or smoke); null: none.
	void setOverlayTarget(Surface *target) { if (target != _overlayTarget) _redraw = true; _overlayTarget = target; }
	/// 3DIso: the map's own picture isn't shown, 3DIso's is in its place: with an overlay target only the overlay pass is
	/// drawn, not the whole map under it as well (twice the map's drawing a frame for one picture, on a slow processor
	/// milliseconds whatever 3DIso's resolution: a player, GitHub issue #309); without one nothing is drawn, only what the
	/// drawing does besides (the camera following a shot, the hidden movement screen). Shown again, it is drawn afresh.
	void setOwnPictureHidden(bool hidden) { if (hidden != _ownPictureHidden) _redraw = true; _ownPictureHidden = hidden; }
	/// 3DIso research: the colour the map's picture is cleared with (its background: black, or TFTD's dark blue).
	int backgroundColor() const { return _bgColor; }
	/// 3DIso research: the shade a tile part is drawn in when OXCE shows the obstacles to a shot (pulsing), else its own.
	int obstacleShadeOf(Tile *tile, int part, int shade) const;
	/// OpenXcom3D: the shade the first-person view lights a tile with, given its own: pulsing while OXCE shows the obstacles to a shot.
	int obstacleTileShade(Tile *tile, int shade) const;
	/// OpenXcom3D: whether OXCE shows the obstacles to a shot now (their tiles' shade pulsing, see obstacleTileShade).
	bool showsObstacles() const { return _showObstacles; }
	/// 3DIso research: where on the map's own picture a point of the screen is, when 3DIso shows it zoomed or turned (the
	/// cursor and the clicks then go to the tile under the mouse in 3DIso's picture); none: as it is.
	void setSelectorTransform(std::function<void(int&, int&)> transform) { _selectorTransform = std::move(transform); }
	/// 3DIso research: what the overlay pass leaves out, because 3DIso draws it in 3D (shots and explosions; smoke and fire).
	void setOverlayLeaves(bool shots, bool smokeFire, bool marks = false, bool items = false) { _overlayNoShots = shots; _overlayNoSmoke = smokeFire; _overlayNoMarks = marks; _overlayNoItems = marks || items; }
	/// 3DIso (research): the map's animation frame (its smoke's and fire's, see FirstPersonView::drawIsoMapSmoke).
	int getAnimFrame() const { return _animFrame; }
	/// 3DIso (research): how many tiles each way the cursor covers (a big unit's: 2).
	int getCursorSize() const { return _cursorSize; }
	/// 3DIso (research): the selected unit's arrow as the map drew it last (its sprite and its corner on the map's canvas); false: none.
	bool getSelectedArrow(const Surface *&arrow, int &x, int &y) const { arrow = _arrow; x = _arrowAt[0]; y = _arrowAt[1]; return _arrowShown; }
	/// 3DIso: when the map drew each overlay pixel, in its order: (tile index) * 8 + the slot in the tile (1 the cursor's back, 7 its front); above all, after every tile.
	const std::vector<Uint32> &overlayKeys() const { return _overlayKeys; }
	/// (OpenXcom3D) Did the map draw its hidden movement screen last (the aliens' turn with nothing of it seen)?
	bool showsHiddenMovement() const { return _hiddenMovementShown; }
	/// (OpenXcom3D) Does the map keep its last picture, not drawn anew (in the aliens' turn after the game turned to another unit, or under the hidden movement screen coming in, see draw)?
	bool showsKeptPicture() const { return _mapKept; }
	/// (OpenXcom3D) Would draw keep the last picture if the map were drawn now? 3DIso asks before the map's draw in a frame.
	bool keepsPictureNow() const;
	/// (OpenXcom3D) The hidden movement screen's veil while it and the map dissolve into each other (see draw), or null.
	Surface *getHiddenVeil() const { return _hiddenVeilShown ? _hiddenVeil : nullptr; }
	/// (OpenXcom3D) Blits the map, and the hidden movement screen's veil over it.
	void blit(SDL_Surface *surface) override;
	/// Is night vision switched on (the toggle, not the hold key)?
	bool isNightVisionOn() const { return _nightVisionOn; }
	void toggleDebugVisionMode();
	/// Gets the debug vision mode Ctrl+End steps through: 0 off, 1 the light halved, 2 full bright (see reShade).
	int getDebugVisionMode() const { return _debugVisionMode; }
	void persistToggles();
	/// Resets obstacle markers.
	void resetObstacles();
	/// Enables obstacle markers.
	void enableObstacles();
	/// Disables obstacle markers.
	void disableObstacles();
};

}
