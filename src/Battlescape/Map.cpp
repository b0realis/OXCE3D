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
#include "Map.h"
#include <cstring>
#include "Camera.h"
#include "UnitSprite.h"
#include "ItemSprite.h"
#include "Pathfinding.h"
#include "TileEngine.h"
#include "Projectile.h"
#include "Explosion.h"
#include "BattlescapeState.h"
#include "Particle.h"
#include "../Mod/Mod.h"
#include "../Engine/Action.h"
#include "../Engine/SurfaceSet.h"
#include "../Engine/Timer.h"
#include "../Engine/Language.h"
#include "../Engine/Palette.h"
#include "../Engine/Game.h"
#include "../Engine/Screen.h"
#include "../Engine/ShaderDraw.h"
#include "../Engine/ShaderMove.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Tile.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/BattleItem.h"
#include "../Ufopaedia/Ufopaedia.h"
#include "../Mod/RuleItem.h"
#include "../Mod/RuleInterface.h"
#include "../Mod/MapDataSet.h"
#include "../Mod/MapData.h"
#include "../Mod/Armor.h"
#include "../Mod/RuleEnviroEffects.h"
#include "BattlescapeMessage.h"
#include "../Savegame/SavedGame.h"
#include "../Interface/NumberText.h"
#include "../Interface/Text.h"
#include "../fmath.h"
#include "../FirstPerson/FirstPersonApi.h"
#include "../FirstPerson/FirstPersonHudIcons.h"


/*
  1) Map origin is top corner.
  2) X axis goes downright. (width of the map)
  3) Y axis goes downleft. (length of the map
  4) Z axis goes up (height of the map)

           0,0
            /\
           /  \
        y+ \  / x+
            \/

  Compass directions

         W  /\  N
           /  \
           \  /
         S  \/  E

  Unit directions

         6  /\  0
           /  \
           \  /
         4  \/  2

  Big units parts

            /\
           /0 \
          /\  /\
         /2 \/1 \
         \  /\  /
          \/3 \/
           \  /
            \/
 */

namespace OpenXcom
{

/**
 * Sets up a map with the specified size and position.
 * @param game Pointer to the core game.
 * @param width Width in pixels.
 * @param height Height in pixels.
 * @param x X position in pixels.
 * @param y Y position in pixels.
 * @param visibleMapHeight Current visible map height.
 */
Map::Map(Game *game, int width, int height, int x, int y, int visibleMapHeight) : InteractiveSurface(width, height, x, y),
	_game(game), _isTFTD(false), _arrow(0), _anyIndicator(false), _isAltPressed(false), _isCtrlPressed(false),
	_selectorX(0), _selectorY(0), _mouseX(0), _mouseY(0), _cursorType(CT_NORMAL), _cursorSize(1), _animFrame(0),
	_projectile(0), _followProjectile(true), _projectileInFOV(false), _explosionInFOV(false), _launch(false), _visibleMapHeight(visibleMapHeight),
	_unitDying(false), _smoothingEngaged(false), _flashScreen(false), _bgColor(15), _projectileSet(0), _showObstacles(false)
{
	// TODO: extract to a better place later
	for (const auto& pair : Options::mods)
	{
		if (pair.second)
		{
			if (pair.first == "xcom2")
			{
				_isTFTD = true;
				break;
			}
		}
	}

	_iconHeight = _game->getMod()->getInterface("battlescape")->getElement("icons")->h;
	_iconWidth = _game->getMod()->getInterface("battlescape")->getElement("icons")->w;
	_messageColor = _game->getMod()->getInterface("battlescape")->getElement("messageWindows")->color;

	auto* itf = _game->getMod()->getInterface("battlescape")->getElement("thinkingProgressBar");
	_hostileBarColor = itf->color;
	_neutralBarColor = itf->color2;
	_borderBarColor = itf->border;

	_smoothCamera = Options::battleSmoothCamera;

	_save = _game->getSavedGame()->getSavedBattle();
	if ((int)(_game->getMod()->getLUTs()->size()) > _save->getDepth())
	{
		_transparencies = &_game->getMod()->getLUTs()->at(_save->getDepth());
	}
	else
	{
		const static std::vector<Uint8> dummy;
		_transparencies = &dummy;
	}

	_spriteWidth = _game->getMod()->getSurfaceSet("BLANKS.PCK")->getFrame(0)->getWidth();
	_spriteHeight = _game->getMod()->getSurfaceSet("BLANKS.PCK")->getFrame(0)->getHeight();
	_message = new BattlescapeMessage(320, (visibleMapHeight < 200)? visibleMapHeight : 200, 0, 0);
	_message->setX(_game->getScreen()->getDX());
	_message->setY((visibleMapHeight - _message->getHeight()) / 2);
	_message->setTextColor(_messageColor);
	_camera = new Camera(_spriteWidth, _spriteHeight, _save->getMapSizeX(), _save->getMapSizeY(), _save->getMapSizeZ(), this, visibleMapHeight);
	_scrollMouseTimer = new Timer(SCROLL_INTERVAL);
	_scrollMouseTimer->onTimer((SurfaceHandler)&Map::scrollMouse);
	_scrollKeyTimer = new Timer(SCROLL_INTERVAL);
	_scrollKeyTimer->onTimer((SurfaceHandler)&Map::scrollKey);
	_camera->setScrollTimer(_scrollMouseTimer, _scrollKeyTimer);
	_obstacleTimer = new Timer(2500);
	_obstacleTimer->stop();
	_obstacleTimer->onTimer((SurfaceHandler)&Map::disableObstacles);

	_txtAccuracy = new Text(44, 18, 0, 0);
	_txtAccuracy->setSmall();
	_txtAccuracy->setPalette(_game->getScreen()->getPalette());
	_txtAccuracy->setHighContrast(true);
	_txtAccuracy->initText(_game->getMod()->getFont("FONT_BIG"), _game->getMod()->getFont("FONT_SMALL"), _game->getLanguage());
	_cacheIsCtrlPressed = false;
	_cacheCursorPosition = TileEngine::invalid;
	_cacheHasLOS = -1;

	_nightVisionOn = false;
	if (Options::oxceToggleNightVisionType == 2)
	{
		// persisted per campaign
		_nightVisionOn = _game->getSavedGame()->getToggleNightVision();
	}
	else if (Options::oxceToggleNightVisionType == 1)
	{
		// persisted per battle
		_nightVisionOn = _save->getToggleNightVision();
	}

	_debugVisionMode = 0;
	if (Options::oxceToggleBrightnessType == 2)
	{
		// persisted per campaign
		_debugVisionMode = _game->getSavedGame()->getToggleBrightness();
	}
	else if (Options::oxceToggleBrightnessType == 1)
	{
		// persisted per battle
		_debugVisionMode = _save->getToggleBrightness();
	}

	_save->setToggleNightVisionTemp(false);
	_save->setToggleNightVisionColorTemp(0);
	_save->setToggleBrightnessTemp(_debugVisionMode);

	_fadeShade = 16;
	_nvColor = 0;
	_fadeTimer = new Timer(FADE_INTERVAL);
	_fadeTimer->onTimer((SurfaceHandler)&Map::fadeShade);
	_fadeTimer->start();

	auto* enviro = _save->getEnviroEffects();
	if (enviro)
	{
		_bgColor = enviro->getMapBackgroundColor();
	}

	_stunIndicator = _game->getMod()->getSurface("FloorStunIndicator", false);
	_woundIndicator = _game->getMod()->getSurface("FloorWoundIndicator", false);
	_burnIndicator = _game->getMod()->getSurface("FloorBurnIndicator", false);
	_shockIndicator = _game->getMod()->getSurface("FloorShockIndicator", false);
	_anyIndicator = _stunIndicator || _woundIndicator || _burnIndicator || _shockIndicator;

	if (enviro)
	{
		if (!enviro->getMapShockIndicator().empty())
		{
			_shockIndicator = _game->getMod()->getSurface(enviro->getMapShockIndicator(), false);
		}
	}

	_vaporParticlesInit.resize(_camera->getMapSizeY() * _camera->getMapSizeX());
	_vaporParticles.resize(_camera->getMapSizeY() * _camera->getMapSizeX());
}

/**
 * Deletes the map.
 */
Map::~Map()
{
	delete _scrollMouseTimer;
	delete _scrollKeyTimer;
	delete _fadeTimer;
	delete _obstacleTimer;
	delete _arrow;
	delete _message;
	delete _hiddenVeil; // (OpenXcom3D)
	delete _camera;
	delete _txtAccuracy;
	for (Projectile *stray : _strays) delete stray;
}

/**
 * Initializes the map.
 */
void Map::init()
{
	// load the tiny arrow into a surface
	int f = Palette::blockOffset(1); // yellow
	int b = 15; // black
	int pixels[81] = { 0, 0, b, b, b, b, b, 0, 0,
					   0, 0, b, f, f, f, b, 0, 0,
					   0, 0, b, f, f, f, b, 0, 0,
					   b, b, b, f, f, f, b, b, b,
					   b, f, f, f, f, f, f, f, b,
					   0, b, f, f, f, f, f, b, 0,
					   0, 0, b, f, f, f, b, 0, 0,
					   0, 0, 0, b, f, b, 0, 0, 0,
					   0, 0, 0, 0, b, 0, 0, 0, 0 };

	_arrow = new Surface(9, 9);
	_arrow->setPalette(this->getPalette());
	_arrow->lock();
	for (int y = 0; y < 9;++y)
		for (int x = 0; x < 9; ++x)
			_arrow->setPixel(x, y, pixels[x+(y*9)]);
	_arrow->unlock();

	_projectile = 0;
	if (_save->getDepth() == 0)
	{
		_projectileSet = _game->getMod()->getSurfaceSet("Projectiles");
	}
	else
	{
		_projectileSet = _game->getMod()->getSurfaceSet("UnderwaterProjectiles");
	}
}

/**
 * Keeps the animation timers running.
 */
void Map::think()
{
	_scrollMouseTimer->think(0, this);
	_scrollKeyTimer->think(0, this);
	_fadeTimer->think(0, this);
	_obstacleTimer->think(0, this);

	// The terrain timer can tick immediately after contact. Age each flash
	// from its own impact instead, including while the last shot settles.
	const Uint32 now = SDL_GetTicks();
	for (auto &spark : _sparks)
	{
		if (!spark.active())
			continue;
		const Uint32 elapsed = now - spark.start;
		const int frame = std::min<int>(spark.duration(), elapsed / SparkFrameMs);
		if (spark.frame != frame)
		{
			spark.frame = frame;
			invalidate();
		}
	}
}

/**
 * Draws the whole map, part by part.
 */
void Map::draw()
{
	if (!_redraw)
	{
		return;
	}

	_redraw = false;

	Tile *t;

	_projectileInFOV = _save->getDebugMode();
	if (_projectile)
	{
		t = _save->getTile(_projectile->getPosition(0).toTile());
		if (_save->getSide() == FACTION_PLAYER || (t && t->getVisible()))
		{
			_projectileInFOV = true;
		}
	}
	_explosionInFOV = std::any_of(_explosions.begin(), _explosions.end(),
		[this](const Explosion *effect) { return isImpactVisible(effect); });

	// (OpenXcom3D: the hidden movement screen made easy on the eyes. A burst from an alien out of sight flipped the whole
	// screen between the map and the hidden movement screen with every round, and a unit seen for a moment flashed the map,
	// a flicker hard on the eyes and a hazard for photosensitive players (the owner's ask). Now the map stays up a second after
	// the last thing of the aliens' turn seen: while the same unit acts there, the map as ever (what the shot just showed); once
	// the game turns to another unit (its camera goes there, seen or not), the last picture kept as it is, nothing drawn
	// anew. And the two screens dissolve into each other over HiddenMovementFadeMs (an ordered dither, the original's own
	// look), so even a screen up for a frame only speckles the other: the screen never changes at once, and not more than
	// once a second each way. The hidden movement screen is a veil over the map, see blit; 3DIso lays it over its own
	// picture, see getHiddenVeil.)
	const Uint32 HiddenMovementHoldMs = 1000, HiddenMovementFadeMs = 250, now = SDL_GetTicks();
	const bool seenNow = seenInAliensTurn();
	// (the camera's place, and its level in z: the map held up is drawn anew only while the camera stays where the last thing
	// seen was; a unit walking out of sight takes it with it, and the map then showed where it went for the hold's second, an
	// unseen unit's whereabouts: a player, GitHub issue #291, "he briefly saw units he should of, behind walls ... during mid
	// fade out", "jumping around vision to unseen units". Now the last picture is kept then, as for another unit.)
	const Position cameraNow = _camera->getMapOffset() + Position(0, 0, _camera->getViewLevel());
	if (seenNow)
	{
		_seenUntil = now + HiddenMovementHoldMs;
		_seenActor = _save->getSelectedUnit();
		_seenCamera = cameraNow;
	}
	else if (_save->getSelectedUnit() != _seenActor || cameraNow != _seenCamera)
	{
		_seenActor = nullptr; // (kept from now on, also if the game turns back to that unit, or the camera comes back)
	}
	const bool holding = !seenNow && (Sint32)(_seenUntil - now) > 0;
	const bool heldUp = holding && _seenActor;
	const double hiddenWanted = seenNow || holding ? 0.0 : 1.0;
	const double fadeStep = (double)(now - _hiddenShareTick) / HiddenMovementFadeMs;
	_hiddenShare = _hiddenShare < 0.0 ? hiddenWanted
		: hiddenWanted > _hiddenShare ? std::min(hiddenWanted, _hiddenShare + fadeStep) : std::max(hiddenWanted, _hiddenShare - fadeStep);
	_hiddenShareTick = now;
	_hiddenMovementShown = _hiddenShare >= 1.0;
	_mapKept = !seenNow && !heldUp && !_hiddenMovementShown;
	// (while it holds or eases, drawn every frame: nothing else may ask for it while the aliens think)
	if (holding || _hiddenShare != hiddenWanted) _redraw = true;
	drawHiddenVeil();
	// (OpenXcom3D, 3DIso: only the overlay pass while the map's own picture is hidden, see setOwnPictureHidden; a picture left
	// stale so is never the one kept, it is drawn afresh first)
	const bool overlayOnly = _ownPictureHidden && _overlayTarget, nothingDrawn = _ownPictureHidden && !_overlayTarget;
	if (_mapKept && !(_ownPictureStale && !overlayOnly && !nothingDrawn))
	{
		return; // (the last picture kept, the veil over it)
	}
	// normally we'd call for a Surface::draw();
	// but we don't want to clear the background with colour 0, which is transparent (aka black)
	// we use colour 15 because that actually corresponds to the colour we DO want in all variations of the xcom and tftd palettes.
	// Note: un-hardcoded the color from 15 to ruleset value, default 15
	if (!overlayOnly && !nothingDrawn)
	{
		ShaderDrawFunc(
			[](Uint8& dest, Uint8 color)
			{
				dest = color;
			},
			ShaderSurface(this),
			ShaderScalar<Uint8>(Palette::blockOffset(0) + _bgColor)
		);
	}
	_ownPictureStale = overlayOnly || nothingDrawn;
	if (!_hiddenMovementShown) // (OpenXcom3D: see above)
	{
		if (nothingDrawn)
		{
			_maskPass = 4; // (the camera following a shot, as the drawing moves it, and nothing drawn: see drawTerrain)
			drawTerrain(this);
			_maskPass = 0;
		}
		else if (!overlayOnly) drawTerrain(this);
		// (OpenXcom3D: the units, items and effects alone, for the Live command feed's drone: see setMaskTarget)
		if (_maskTarget)
		{
			_maskTarget->clear();
			_maskPass = _maskItems ? 1 : 2;
			drawTerrain(_maskTarget);
			_maskPass = 0;
		}
		if (_overlayTarget)
		{
			_overlayTarget->clear();
			const size_t pixels = (size_t)_overlayTarget->getWidth() * _overlayTarget->getHeight();
			_overlayKeys.assign(pixels, 0xFFFFFFFFu);
			_overlayShadow.assign(pixels, 0);
			_maskPass = 3;
			drawTerrain(_overlayTarget);
			_maskPass = 0;
			// What was drawn after the tiles (the arrows, the path's numbers, explosions) is over everything.
			SDL_Surface *drawn = _overlayTarget->getSurface();
			for (int y = 0; y < _overlayTarget->getHeight(); ++y)
				for (int x = 0; x < _overlayTarget->getWidth(); ++x)
				{
					const size_t i = (size_t)y * _overlayTarget->getWidth() + x;
					if (((const Uint8*)drawn->pixels)[y * drawn->pitch + x] != _overlayShadow[i]) _overlayKeys[i] = 0xFFFFFFFFu;
				}
		}
	}
	else
	{
		_message->blit(this->getSurface());
		if (_maskTarget) _maskTarget->clear(); // (OpenXcom3D)
		if (_overlayTarget) _overlayTarget->clear(); // (3DIso research)
	}
}

/**
 * (OpenXcom3D) Is anything of the aliens' turn in sight now: the unit acting, a unit dying, a shot or a blast (as draw
 * finds _projectileInFOV and _explosionInFOV), or it isn't the aliens' turn at all.
 */
bool Map::seenInAliensTurn() const
{
	if ((_save->getSelectedUnit() && _save->getSelectedUnit()->getVisible()) || _unitDying || _save->getSide() == FACTION_PLAYER || _save->getDebugMode())
	{
		return true;
	}
	if (_projectile)
	{
		const Tile *tile = _save->getTile(_projectile->getPosition(0).toTile());
		if (tile && tile->getVisible()) return true;
	}
	return std::any_of(_explosions.begin(), _explosions.end(),
		[this](const Explosion *effect) { return isImpactVisible(effect); });
}

bool Map::isImpactVisible(const Explosion *effect) const
{
	if (effect->isBig() || _save->getDebugMode())
		return true;
	const Tile *tile = _save->getTile(effect->getPosition().toTile());
	return tile && tile->getVisible();
}

/**
 * (OpenXcom3D) Would draw keep the last picture if the map were drawn now (see draw: nothing seen, and not held up on the
 * unit and the camera last seen)? 3DIso decides whether to draw anew in the battle's think, after the game has moved on
 * (turned to the next unit and its camera there, a level up after an unseen unit) and before the map's draw finds out:
 * asked showsKeptPicture, last frame's answer, it drew one frame where the game's camera went, and kept that one as its
 * picture through the hold and the hidden movement screen coming in (a player, GitHub issue #300: "view showing moving
 * units through walls still seems to happen", after #291).
 */
bool Map::keepsPictureNow() const
{
	if (seenInAliensTurn())
	{
		return false;
	}
	const Uint32 now = SDL_GetTicks();
	const Position cameraNow = _camera->getMapOffset() + Position(0, 0, _camera->getViewLevel());
	const bool heldUp = (Sint32)(_seenUntil - now) > 0 && _seenActor && _save->getSelectedUnit() == _seenActor && cameraNow == _seenCamera;
	return !heldUp;
}

/**
 * (OpenXcom3D) The hidden movement screen's veil: its pixels where an ordered dither (4x4, the original's own look) takes
 * them at the share the screen is eased to (see draw), see-through elsewhere. Made while the share is above none; at all
 * of it the map is the screen itself, and the veil only for 3DIso: it decides to show before the map is drawn, so on the
 * frame the screen comes in fully its picture still shows, all under the veil.
 */
void Map::drawHiddenVeil()
{
	_hiddenVeilShown = _hiddenShare > 0.0;
	if (!_hiddenVeilShown) return;
	if (!_hiddenVeil || _hiddenVeil->getWidth() != getWidth() || _hiddenVeil->getHeight() != getHeight())
	{
		delete _hiddenVeil;
		_hiddenVeil = new Surface(getWidth(), getHeight());
		_hiddenVeil->setPalette(getPalette());
	}
	_hiddenVeil->setX(getX());
	_hiddenVeil->setY(getY());
	// (the hidden movement screen as draw makes it: the background colour, the message over it; colour 0 would be
	// see-through, so another stands in if the background colour is 0)
	const Uint8 background = Palette::blockOffset(0) + _bgColor;
	SDL_Surface *veil = _hiddenVeil->getSurface();
	SDL_FillRect(veil, nullptr, background ? background : 1);
	_message->blit(veil);
	static const Uint8 Bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
	const int taken = (int)std::lround(_hiddenShare * 16.0);
	for (int y = 0; y < veil->h; ++y)
	{
		Uint8 *row = (Uint8 *)veil->pixels + (size_t)y * veil->pitch;
		for (int x = 0; x < veil->w; ++x)
		{
			if (Bayer[y & 3][x & 3] >= taken) row[x] = 0;
		}
	}
}

/**
 * (OpenXcom3D) The map, and over it the hidden movement screen's veil while the two dissolve into each other (see draw).
 */
void Map::blit(SDL_Surface *surface)
{
	InteractiveSurface::blit(surface);
	if (_hiddenVeilShown && _hiddenShare < 1.0 && _hiddenVeil && _visible && !_hidden) _hiddenVeil->blit(surface);
}

void Map::refreshAIProgress(int progress)
{
	if (_save->getSide() == FACTION_NEUTRAL)
	{
		_message->setProgressBarColor(_neutralBarColor, _borderBarColor);
	}
	else
	{
		_message->setProgressBarColor(_hostileBarColor, _borderBarColor);
	}
	_message->setProgressValue(progress);
}

/**
 * Replaces a certain amount of colors in the surface's palette.
 * @param colors Pointer to the set of colors.
 * @param firstcolor Offset of the first color to replace.
 * @param ncolors Amount of colors to replace.
 */
void Map::setPalette(const SDL_Color *colors, int firstcolor, int ncolors)
{
	Surface::setPalette(colors, firstcolor, ncolors);
	FirstPerson::mapIconColors(getPalette(), _mapIconColors);
	for (auto* mds : *_save->getMapDataSets())
	{
		mds->getSurfaceset()->setPalette(colors, firstcolor, ncolors);
	}
	_message->setPalette(colors, firstcolor, ncolors);
	if (_hiddenVeil) _hiddenVeil->setPalette(colors, firstcolor, ncolors); // (OpenXcom3D)
	refreshHiddenMovementBackground();
	_message->initText(_game->getMod()->getFont("FONT_BIG"), _game->getMod()->getFont("FONT_SMALL"), _game->getLanguage());
	_message->setText(_game->getLanguage()->getString("STR_HIDDEN_MOVEMENT"), _game->getLanguage()->getString("STR_THINKING"));
}

void Map::refreshHiddenMovementBackground()
{
	_message->setBackground(_game->getMod()->getSurface(_save->getHiddenMovementBackground()));
}

/**
 * Get shade of wall.
 * @param part For what wall do calculations.
 * @param tileFrot Tile of wall.
 * @return Current shade of wall.
 */
int Map::getWallShade(TilePart part, Tile* tileFrot)
{
	int shade;
	if (tileFrot->isDiscovered(O_FLOOR))
	{
		shade = reShade(tileFrot);
	}
	else
	{
		shade = 16;
	}
	if (part)
	{
		const MapData *wall = tileFrot->displayPart(part);
		if (wall && (wall->isDoor() || wall->isUFODoor()) && tileFrot->isDiscovered(part))
		{
			Position offset =
				part == O_NORTHWALL ? Position(1,0,0) :
				part == O_WESTWALL ? Position(0,1,0) :
					throw Exception("Unsupported tile part for wall shade");

			Tile *tileBehind = _save->getTile(tileFrot->getPosition() - offset);

			shade = std::min(reShade(tileFrot), tileBehind ? tileBehind->getShade() + 5 : 16);
		}
	}
	return shade;
}

/**
 * Check two positions if have same XY cords
 */
static bool positionHaveSameXY(Position a, Position b)
{
	return a.x == b.x && a.y == b.y;
}

/**
 * Check two positions if have same XY cords
 */
static bool positionInRangeXY(Position a, Position b, int diff)
{
	return std::abs(a.x - b.x) <= diff && std::abs(a.y - b.y) <= diff;
}

namespace
{

static const int ArrowBobOffsets[8] = {0,1,2,1,0,1,2,1};

static const int ArrowColorsUFO[4]  = { 6,  3, 14, 4 }; // white,    red, blue, green
static const int ArrowColorsTFTD[4] = { 4, 11, 16, 6 }; // white, orange, blue, green

int getArrowBobForFrame(int frame)
{
	return ArrowBobOffsets[frame % 8];
}

int getShadePulseForFrame(int shade, int frame)
{
	if (shade > 7) shade = 7;
	if (shade < 2) shade = 2;
	shade += (ArrowBobOffsets[frame % 8] * 2 - 2);
	return shade;
}

}

/**
 * Draw part of unit graphic that overlap current tile.
 * @param surface
 * @param unitTile
 * @param currTile
 * @param currTileScreenPosition
 * @param shade
 * @param obstacleShade
 * @param topLayer
 */
void Map::drawUnit(UnitSprite &unitSprite, Tile *unitTile, Tile *currTile, Position currTileScreenPosition, bool topLayer, BattleUnit* movingUnit)
{
	if (_maskPass == 3) return; // (3DIso research: the overlays alone)
	const int tileFoorWidth = 32;
	const int tileFoorHeight = 16;
	const int tileHeight = 40;

	if (!unitTile)
	{
		return;
	}
	BattleUnit* bu = unitTile->getOverlappingUnit(_save, TUO_ALWAYS);
	// (OpenXcom3D: setting "Quick deaths": a unit down a moment ago still falls on its tiles, drawn
	// in its fall's pose: on the tile still for a moment, then gone from it, see
	// FirstPerson::quickFallPhase and quickFallOn.)
	BattleUnit* quickFall = nullptr;
	if (bu)
	{
		quickFall = FirstPerson::quickFallPhase(bu) >= 0 ? bu : nullptr;
	}
	else
	{
		quickFall = bu = FirstPerson::quickFallOn(_save, unitTile);
	}
	Position unitOffset;
	bool unitFromBelow = false;
	bool unitFromAbove = false;
	if (quickFall && !quickFall->getTile())
	{
		// (on its own tiles, where it lay)
	}
	else if (bu)
	{
		if (bu != unitTile->getUnit())
		{
			unitFromBelow = true;
		}
	}
	else if (movingUnit && unitTile == currTile)
	{
		auto* upperTile = _save->getAboveTile(unitTile);
		if (upperTile && upperTile->hasNoFloor(_save))
		{
			bu = upperTile->getUnit();
		}
		if (bu != movingUnit)
		{
			return;
		}
		unitFromAbove = true;
	}
	else
	{
		return;
	}

	if (!(bu->getVisible() || _save->getDebugMode()))
	{
		return;
	}

	unitOffset.x = unitTile->getPosition().x - bu->getPosition().x;
	unitOffset.y = unitTile->getPosition().y - bu->getPosition().y;
	int part = unitOffset.x + unitOffset.y*2;

	bool moving = bu->getStatus() == STATUS_WALKING || bu->getStatus() == STATUS_FLYING;
	int bonusWidth = moving ? 0 : tileFoorWidth;
	int topMargin = 0;
	int bottomMargin = 0;

	//if unit is from below then we draw only part that in in tile
	if (unitFromBelow)
	{
		bottomMargin = -tileFoorHeight / 2;
		topMargin = tileFoorHeight;
	}
	else if (topLayer)
	{
		topMargin = 2 * tileFoorHeight;
	}
	else
	{
		const Tile *top = _save->getAboveTile(unitTile);
		if (top && top->getOverlappingUnit(_save, TUO_ALWAYS) == bu)
		{
			topMargin = -tileFoorHeight / 2;
		}
		else
		{
			topMargin = tileFoorHeight;
		}
	}

	GraphSubset mask = GraphSubset(tileFoorWidth + bonusWidth, tileHeight + topMargin + bottomMargin).offset(currTileScreenPosition.x - bonusWidth / 2, currTileScreenPosition.y - topMargin);

	if (moving)
	{
		GraphSubset leftMask = mask.offset(-tileFoorWidth/2, 0);
		GraphSubset rightMask = mask.offset(+tileFoorWidth/2, 0);
		int direction = bu->getDirection();
		Position partCurr = currTile->getPosition();
		Position partDest = bu->getDestination() + unitOffset;
		Position partLast = bu->getLastPosition() + unitOffset;
		bool isTileDestPos = positionHaveSameXY(partDest, partCurr);
		bool isTileLastPos = positionHaveSameXY(partLast, partCurr);

		if (unitFromAbove && partLast != unitTile->getPosition())
		{
			//this tile is below moving unit and it do not change levels, nothing to draw
			return;
		}

		//adjusting mask
		if (positionHaveSameXY(partLast, partDest))
		{
			if (currTile == unitTile)
			{
				//no change
			}
			else
			{
				//nothing to draw
				return;
			}
		}
		else if (isTileDestPos)
		{
			//unit is moving to this tile
			switch (direction)
			{
			case 0:
			case 1:
				mask = GraphSubset::intersection(mask, rightMask);
				break;
			case 2:
				//no change
				break;
			case 3:
				//no change
				break;
			case 4:
				//no change
				break;
			case 5:
			case 6:
				mask = GraphSubset::intersection(mask, leftMask);
				break;
			case 7:
				//nothing to draw
				return;
			}
		}
		else if (isTileLastPos)
		{
			//unit is exiting this tile
			switch (direction)
			{
			case 0:
				//no change
				break;
			case 1:
			case 2:
				mask = GraphSubset::intersection(mask, leftMask);
				break;
			case 3:
				//nothing to draw
				return;
			case 4:
			case 5:
				mask = GraphSubset::intersection(mask, rightMask);
				break;
			case 6:
				//no change
				break;
			case 7:
				//no change
				break;
			}
		}
		else
		{
			Position leftPos = partCurr + Position(-1, 0, 0);
			Position rightPos = partCurr + Position(0, -1, 0);
			if (!topLayer && (partDest.z > partCurr.z || partLast.z > partCurr.z))
			{
				//unit change layers, it will be drawn by upper layer not lower.
				return;
			}
			else if (
				(direction == 1 && (partDest == rightPos || partLast == leftPos)) ||
				(direction == 5 && (partDest == leftPos || partLast == rightPos)))
			{
				mask = GraphSubset(tileFoorWidth, tileHeight + 2 * tileFoorHeight).offset(currTileScreenPosition.x, currTileScreenPosition.y - 2 * tileFoorHeight);
			}
			else
			{
				//unit is not moving close to tile
				return;
			}
		}
	}
	else if (unitTile != currTile || unitFromAbove)
	{
		return;
	}

	Position tileScreenPosition;
	_camera->convertMapToScreen(unitTile->getPosition() + Position(0,0, (-unitFromBelow) + (+unitFromAbove)), &tileScreenPosition);
	tileScreenPosition += _camera->getMapOffset();

	//get shade helpers
	auto getTileShade = [&](Tile* tile)
	{
		return tile ? (tile->isDiscovered(O_FLOOR) ? reShade(tile) : 16) : 16;
	};
	auto getMixedTileShade = [&](Tile* tile, int heightOffset, bool below)
	{
		int shadeLower = 0;
		int shadeUpper = 0;
		if (below)
		{
			shadeLower = getTileShade(_save->getBelowTile(tile));
			shadeUpper = getTileShade(tile);
		}
		else
		{
			shadeLower = getTileShade(tile);
			shadeUpper = getTileShade(_save->getAboveTile(tile));
		}

		return Interpolate(shadeLower, shadeUpper, -heightOffset, Position::TileZ);
	};

	// draw unit
	int shade = 0;
	UnitWalkingOffset offsets = calculateWalkingOffset(bu);
	if (moving)
	{
		const Position start = bu->getPosition();
		const Position end = bu->getDestination();
		const auto minLevel = std::min(start.z, end.z); // Sint16
		const int startShade = getMixedTileShade(_save->getTile(start), start.z == minLevel ? offsets.TerrainLevelOffset : 0, false);
		const int endShade = getMixedTileShade(_save->getTile(end), end.z == minLevel ? offsets.TerrainLevelOffset : 0, false);
		shade = Interpolate(startShade, endShade, offsets.NormalizedMovePhase, 16);
	}
	else
	{
		shade = getMixedTileShade(currTile, offsets.TerrainLevelOffset, unitFromBelow);
		if (_showObstacles && unitTile->getObstacle(4))
		{
			shade = getShadePulseForFrame(shade, _animFrame);
		}
	}
	if (_debugVisionMode == 1)
	{
		shade = std::min(+NIGHT_VISION_SHADE, shade);
	}
	FirstPerson::QuickFallPose fallPose(quickFall); // (OpenXcom3D: a quick fall's frame, see above)
	unitSprite.draw(bu, part, tileScreenPosition.x + offsets.ScreenOffset.x, tileScreenPosition.y + offsets.ScreenOffset.y, shade, mask, _isAltPressed && !_isCtrlPressed);
}

/**
 * OXCE cursor information. The classic overlay is absent in rotated and GPU
 * views, so both renderers ask the map for the same text and palette index.
 * Read the modifiers now, even when the map itself hasn't drawn this frame.
 */
Map::CursorInfo Map::getCursorInfo(CursorType cursor, Tile *tile)
{
	CursorInfo info{ "", static_cast<Uint8>(Palette::blockOffset(Pathfinding::green - 1) - 1) };
	auto *battle = _save->getBattleGame();
	auto *action = battle ? battle->getCurrentAction() : nullptr;
	if (cursor < CT_AIM || !tile || !action || !action->actor || !action->weapon) return info;

	const RuleItem *weapon = action->weapon->getRules();
	const Position &at = tile->getPosition();
	const int distanceSq = action->actor->distance3dToPositionSq(at);
	const bool alt = _game->isAltPressed(true);
	const bool show = Options::oxceShowAccuracyOnCrosshair == 2 ||
		(Options::oxceShowAccuracyOnCrosshair == 1 && Options::battleUFOExtenderAccuracy);
	const Uint8 red = Palette::blockOffset(Pathfinding::red - 1) - 1;
	if (!alt && (cursor == CT_PSI || cursor == CT_WAYPOINT) && weapon->isOutOfRange(distanceSq))
		return { "0%", red, true };
	if (!show || (cursor == CT_THROW && Options::oxceDisableInfoOnThrowCursor)) return info;
	if (!alt && cursor != CT_AIM && cursor != CT_THROW) return info;

	const int distance = (int)std::ceil(std::sqrt((float)distanceSq));
	auto attack = BattleActionAttack::GetBeforeShoot(*action);
	if (cursor == CT_AIM || cursor == CT_THROW)
	{
		int accuracy = BattleUnit::getFiringAccuracy(attack, _game->getMod());
		int upper, lower;
		const int dropoff = weapon->calculateLimits(upper, lower, _save->getDepth(), action->type);
		const Uint8 yellow = Palette::blockOffset(Pathfinding::yellow - 1) - 1;
		if (distance > upper) { accuracy -= (distance - upper) * dropoff; info.color = yellow; }
		else if (distance < lower) { accuracy -= (lower - distance) * dropoff; info.color = yellow; }

		const int penalty = weapon->getNoLOSAccuracyPenalty(_game->getMod());
		if (penalty != -1)
		{
			const bool ctrl = _game->isCtrlPressed(true);
			if (_cacheHasLOS == -1 || _cacheCursorPosition != at || _cacheIsCtrlPressed != ctrl || _cacheShooter != action->actor)
			{
				auto *unit = tile->getUnit();
				_cacheHasLOS = unit && (unit->getVisible() || _save->getDebugMode())
					? _save->getTileEngine()->visible(action->actor, tile)
					: _save->getTileEngine()->isTileInLOS(action, tile, true);
				_cacheCursorPosition = at;
				_cacheIsCtrlPressed = ctrl;
				_cacheShooter = action->actor;
			}
			if (!_cacheHasLOS) { accuracy = accuracy * penalty / 100; info.color = yellow; }
		}
		info.outOfRange = action->type == BA_THROW
			? weapon->isOutOfThrowRange(distanceSq, _save->getDepth()) : weapon->isOutOfRange(distanceSq);
		if (accuracy <= 0 || info.outOfRange) { accuracy = 0; info.color = red; }
		info.text = std::to_string(accuracy) + "%";
	}
	if (!alt) return info;

	// An ammunition change can change both damage and research eligibility.
	const RuleItem *rule = weapon;
	if (weapon->getBattleType() != BT_PSIAMP && action->weapon->needsAmmoForAction(action->type))
		rule = attack.damage_item ? attack.damage_item->getRules() : nullptr;
	if (_cacheWeapon != weapon || _cacheDamage != rule)
	{
		auto *campaign = _game->getSavedGame();
		auto known = [&](const RuleItem *item) {
			auto *article = _game->getMod()->getUfopaediaArticle(item->getType(), false);
			return !article || Ufopaedia::isArticleAvailable(campaign, article);
		};
		_cacheDamageKnown = rule && (campaign->getMonthsPassed() == -1 || (known(rule) && (weapon == rule || known(weapon))));
		_cacheWeapon = weapon;
		_cacheDamage = rule;
	}
	if (!rule || !_cacheDamageKnown)
	{
		info.text += info.text.empty() ? "?-?" : "\n?-?";
		return info;
	}

	// OXCE shows a range, never the hidden target's actual psi defence.
	const bool psi = rule->getBattleType() == BT_PSIAMP;
	if (psi)
	{
		const float range = Position::distance(action->actor->getPosition().toVoxel(), at.toVoxel());
		const int low = (int)(BattleUnit::getPsiAccuracy(attack) - 30.0f - rule->getPsiAccuracyRangeReduction(range));
		const int high = low + 55;
		info.text += high <= 0 ? "0%" : std::to_string(low) + "-" + std::to_string(high) + "%";
	}
	if (!psi || action->type == BA_USE)
	{
		const RuleItem *source = weapon->getIgnoreAmmoPower() ? weapon : rule;
		const int power = std::max(0, (int)(source->getPowerBonus(attack) - source->getPowerRangeReduction(distance * Position::TileXY)));
		const auto *damage = rule->getDamageType();
		if (!info.text.empty()) info.text += '\n';
		info.text += std::to_string(damage->getRandomDamage(power, 1)) + "-" + std::to_string(damage->getRandomDamage(power, 2));
		if (damage->RandomType == DRT_UFO_WITH_TWO_DICE) info.text += '*';
	}
	return info;
}

// Both scanner screens stamp the turn on each detected unit. Keep the
// column on the viewed floor so changing level changes only the symbol.
// A fixed anchor avoids exposing the unit's size, stance or float height.
void Map::forEachScannerContact(const std::function<void(const Position &, int)> &draw) const
{
	if (_cursorType == CT_NONE || _save->getSide() != FACTION_PLAYER || !_game->isAltPressed(true)) return;
	const int level = _camera->getViewLevel();
	for (const auto *unit : *_save->getUnits())
	{
		if (unit->getScannedTurn() != _save->getTurn() || unit->getFaction() == FACTION_PLAYER || unit->isOut()) continue;
		const Position &at = unit->getPosition();
		const Position anchor = Position(at.x, at.y, level).toVoxel() + Position(8, 8, 21);
		draw(anchor, at.z - level);
	}
}

/**
 * Draw the terrain.
 * Keep this function as optimised as possible. It's big to minimise overhead of function calls.
 * @param surface The surface to draw on.
 */
void Map::drawTerrain(Surface *surface)
{
	// Options can change while the battle is open. Use the same preview flags as the next movement click.
	const PathPreview preview = Options::traceAI ? PATH_ARROW_TU : Options::battleNewPreviewPath;
	const bool previewArrows = preview & PATH_ARROWS;
	const bool previewTu = preview & PATH_TU_COST;
	const bool previewEnergy = preview & PATH_ENERGY_COST;
	const bool customIcons = FirstPerson::hasOptionsTab(_game->getMod());
	const bool modernIcons = customIcons && Options::fpsHudIcons == HudIcons::Modern;
	// With the empty-space cursor enabled, 3DIso also handles normal
	// selection when effects are off. Keep the classic map unchanged.
	const bool cursorIn3D = _maskPass == 3 && (_overlayNoMarks
		|| (_cursorType == CT_NORMAL && Options::fpsIsoEmptyCursor));
	_isAltPressed = _game->isAltPressed(true);
	_isCtrlPressed = _game->isCtrlPressed(true);
	int frameNumber = 0;
	SurfaceRaw<const Uint8> tmpSurface;
	Tile *tile;
	int beginX = 0, endX = _save->getMapSizeX() - 1;
	int beginY = 0, endY = _save->getMapSizeY() - 1;
	int beginZ = 0, endZ = _save->getMapSizeZ() - 1;
	Position mapPosition, screenPosition, bulletPositionScreen, movingUnitPosition;
	int bulletLowX=16000, bulletLowY=16000, bulletLowZ=16000, bulletHighX=0, bulletHighY=0, bulletHighZ=0;
	int dummy;
	BattleUnit *movingUnit = _save->getTileEngine()->getMovingUnit();
	int tileShade, tileColor, obstacleShade;
	UnitSprite unitSprite(surface, _game->getMod(), _save, _animFrame, _save->getDepth() != 0,
		_isTFTD ? ArrowColorsTFTD[1] : ArrowColorsUFO[1], _isTFTD ? ArrowColorsTFTD[2] : ArrowColorsUFO[2]);
	ItemSprite itemSprite(surface, _game->getMod(), _save, _animFrame);

	const int halfAnimFrame = (_animFrame / 2) % 4;
	const int halfAnimFrameRest = (_animFrame % 2);

	NumberText *_numWaypid = 0;

	// (OpenXcom3D: the rounds flying beside the projectile, the other gun's and a shotgun's pellets,
	// and the misses of a shot that ended flying on to the map's edge (see moveStrays), each with
	// the tiles its sprites span, as the projectile's below: drawn only there, since checking every
	// tile on the screen for every pellet made a shotgun's blast crawl on the map; each where it's
	// seen, as the projectile is)
	moveStrays();
	struct BulletBeside { const Projectile *bullet; int lowX, lowY, highX, highY; };
	std::vector<BulletBeside> bulletsBeside;
	std::vector<const Projectile*> beside(_strays.begin(), _strays.end());
	if (_projectile && !_projectile->getItem())
	{
		if (_partnerProjectile) beside.push_back(_partnerProjectile);
		beside.insert(beside.end(), _pellets.begin(), _pellets.end());
	}
	for (const Projectile *bullet : beside)
	{
		const Tile *bulletTile = _save->getTile(bullet->getPosition(0).toTile());
		if (!_save->getDebugMode() && _save->getSide() != FACTION_PLAYER && !(bulletTile && bulletTile->getVisible()))
		{
			continue;
		}
		BulletBeside span = { bullet, 16000, 16000, 0, 0 };
		for (int i = 0; i < BULLET_SPRITES; ++i)
		{
			const Position voxel = bullet->getPosition(1-i);
			span.lowX = std::min(span.lowX, voxel.x / 16);
			span.lowY = std::min(span.lowY, voxel.y / 16);
			span.highX = std::max(span.highX, voxel.x / 16);
			span.highY = std::max(span.highY, voxel.y / 16);
		}
		bulletsBeside.push_back(span);
	}

	// A hit can outlive its projectile. Only the main picture owns the camera.
	// 3DIso supplies its rotated projection separately, before drawing the overlay.
	if (!_ownPictureHidden && !_maskPass && _projectileCamera.mode == ProjectileCamera::Smart)
	{
		updateProjectileCamera([this](const Position &voxel)
		{
			Position point;
			_camera->convertVoxelToScreen(voxel, &point);
			int left = 0, top = 0, right = getWidth(), bottom = _visibleMapHeight;
			_camera->viewWindow(left, top, right, bottom);
			return point.x >= left && point.x < right && point.y >= top && point.y < bottom;
		});
	}

	// if we got bullet, get the highest x and y tiles to draw it on
	// (OpenXcom3D: not one that landed while the rest of its shot flies on: it's gone; and drawn
	// while hits play too: with each pellet on its own, or a volley's other round landing first,
	// the shot's earlier hits play while it still flies, which the game itself never has)
	if (_projectile && !_projectileLanded)
	{
		int part = _projectile->getItem() ? 0 : BULLET_SPRITES-1;
		for (int i = 0; i <= part; ++i)
		{
			if (_projectile->getPosition(1-i).x < bulletLowX)
				bulletLowX = _projectile->getPosition(1-i).x;
			if (_projectile->getPosition(1-i).y < bulletLowY)
				bulletLowY = _projectile->getPosition(1-i).y;
			if (_projectile->getPosition(1-i).z < bulletLowZ)
				bulletLowZ = _projectile->getPosition(1-i).z;
			if (_projectile->getPosition(1-i).x > bulletHighX)
				bulletHighX = _projectile->getPosition(1-i).x;
			if (_projectile->getPosition(1-i).y > bulletHighY)
				bulletHighY = _projectile->getPosition(1-i).y;
			if (_projectile->getPosition(1-i).z > bulletHighZ)
				bulletHighZ = _projectile->getPosition(1-i).z;
		}
		// divide by 16 to go from voxel to tile position
		bulletLowX = bulletLowX / 16;
		bulletLowY = bulletLowY / 16;
		bulletLowZ = bulletLowZ / 24;
		bulletHighX = bulletHighX / 16;
		bulletHighY = bulletHighY / 16;
		bulletHighZ = bulletHighZ / 24;

		// if the projectile is outside the viewport - center it back on it
		_camera->convertVoxelToScreen(_projectile->getPosition(), &bulletPositionScreen);

		if (_projectileInFOV && getFollowProjectile())
		{
			// (OpenXcom3D: with the map in a window of the screen, the window's edges and middle; else the screen's as ever)
			int viewLeft = 0, viewTop = 0, viewRight = surface->getWidth(), viewBottom = _visibleMapHeight;
			_camera->viewWindow(viewLeft, viewTop, viewRight, viewBottom);
			Position newCam = _camera->getMapOffset();
			// (OpenXcom3D: the camera's level within the map's, as setViewLevel keeps it: a round flying over the top level
			// set a level the map hasn't, which the map draws as its top one but 3DIso's cut took as it was)
			const int bulletLevel = std::min(bulletHighZ, _save->getMapSizeZ() - 1);
			if (newCam.z != bulletLevel) //switch level
			{
				newCam.z = bulletLevel;
				if (_projectileInFOV)
				{
					_camera->setMapOffset(newCam);
					_camera->convertVoxelToScreen(_projectile->getPosition(), &bulletPositionScreen);
				}
			}
			if (_smoothCamera)
			{
				if (_launch)
				{
					_launch = false;
					if ((bulletPositionScreen.x < viewLeft + 1 || bulletPositionScreen.x > viewRight - 1 ||
						bulletPositionScreen.y < viewTop + 1 || bulletPositionScreen.y > viewBottom - 1))
					{
						_camera->centerOnPosition(Position(bulletLowX, bulletLowY, bulletLevel), false);
						_camera->convertVoxelToScreen(_projectile->getPosition(), &bulletPositionScreen);
					}
				}
				if (!_smoothingEngaged)
				{
					if (bulletPositionScreen.x < viewLeft + 1 || bulletPositionScreen.x > viewRight - 1 ||
						bulletPositionScreen.y < viewTop + 1 || bulletPositionScreen.y > viewBottom - 1)
					{
						_smoothingEngaged = true;
					}
				}
				else
				{
					_camera->jumpXY((viewLeft + viewRight) / 2 - bulletPositionScreen.x, (viewTop + viewBottom) / 2 - bulletPositionScreen.y);
				}
			}
			else
			{
				bool enough;
				do
				{
					enough = true;
					if (bulletPositionScreen.x < viewLeft)
					{
						_camera->jumpXY(+(viewRight - viewLeft), 0);
						enough = false;
					}
					else if (bulletPositionScreen.x > viewRight)
					{
						_camera->jumpXY(-(viewRight - viewLeft), 0);
						enough = false;
					}
					else if (bulletPositionScreen.y < viewTop)
					{
						_camera->jumpXY(0, +(viewBottom - viewTop));
						enough = false;
					}
					else if (bulletPositionScreen.y > viewBottom)
					{
						_camera->jumpXY(0, -(viewBottom - viewTop));
						enough = false;
					}
					_camera->convertVoxelToScreen(_projectile->getPosition(), &bulletPositionScreen);
				}
				while (!enough);
			}
		}
	}

	if (_maskPass == 4) return; // (OpenXcom3D, 3DIso: the camera moved with the shot, nothing drawn, see setOwnPictureHidden)
	// get corner map coordinates to give rough boundaries in which tiles to redraw are
	_camera->convertScreenToMap(0, 0, &beginX, &dummy);
	_camera->convertScreenToMap(surface->getWidth(), 0, &dummy, &beginY);
	_camera->convertScreenToMap(surface->getWidth() + _spriteWidth, surface->getHeight() + _spriteHeight, &endX, &dummy);
	_camera->convertScreenToMap(0, surface->getHeight() + _spriteHeight, &dummy, &endY);
	beginY -= (_camera->getViewLevel() * 2);
	beginX -= (_camera->getViewLevel() * 2);
	if (beginX < 0)
		beginX = 0;
	if (beginY < 0)
		beginY = 0;

	if (!_camera->getShowAllLayers())
	{
		endZ = std::min(endZ, _camera->getViewLevel());
	}
	if (_camera->getShowSingleLayer())
	{
		beginZ = _camera->getViewLevel();
		endZ = _camera->getViewLevel();
	}


	bool pathfinderTurnedOn = _save->getPathfinding()->isPathPreviewed();

	if (!_waypoints.empty() || (pathfinderTurnedOn && (previewTu || previewEnergy)))
	{
		_numWaypid = new NumberText(15, 15, 20, 30);
		_numWaypid->setPalette(getPalette());
		_numWaypid->setColor(pathfinderTurnedOn ? _messageColor + 1 : Palette::blockOffset(1));
	}

	if (movingUnit)
	{
		movingUnitPosition = movingUnit->getPosition();
	}

	surface->lock();
	const Position cameraPos = _camera->getMapOffset();
	// (3DIso research, the overlay pass: the pixels a tile's drawing changed get that tile's key, see overlayKeys)
	auto noteOverlay = [&](int x0, int y0, Uint32 key) {
		if (_maskPass != 3) return;
		SDL_Surface *drawn = surface->getSurface();
		const int w = surface->getWidth(), h = surface->getHeight();
		const int left = std::max(0, x0 - 16), right = std::min(w, x0 + 48);
		if (left >= right) return;
		for (int y = std::max(0, y0 - 16); y < std::min(h, y0 + 56); ++y)
		{
			// (a row nothing was drawn on since: skipped eight pixels at a time, most of them)
			const Uint8 *row = (const Uint8*)drawn->pixels + y * drawn->pitch;
			Uint8 *shadow = &_overlayShadow[(size_t)y * w];
			int x = left;
			for (; x + 8 <= right; x += 8)
			{
				Uint64 now, before;
				std::memcpy(&now, row + x, 8);
				std::memcpy(&before, shadow + x, 8);
				if (now != before) break;
			}
			for (; x < right; ++x)
			{
				if (row[x] != shadow[x]) { shadow[x] = row[x]; _overlayKeys[(size_t)y * w + x] = key; }
			}
		}
	};
	int noteX = 0, noteY = 0;
	Uint32 noteTile = 0;
	bool notePending = false;
	for (int itZ = beginZ; itZ <= endZ; itZ++)
	{
		bool topLayer = itZ == endZ;
		for (int itY = beginY; itY < endY; itY++)
		{
			mapPosition = Position(beginX, itY, itZ);
			tile = _save->getTile(mapPosition);
			for (int itX = beginX; itX < endX; itX++, mapPosition.x++, tile++)
			{
				_camera->convertMapToScreen(mapPosition, &screenPosition);
				screenPosition += cameraPos;

				// only render cells that are inside the surface
				if (screenPosition.x > -_spriteWidth && screenPosition.x < surface->getWidth() + _spriteWidth &&
					screenPosition.y > -_spriteHeight && screenPosition.y < surface->getHeight() + _spriteHeight )
				{
					{
						// (PROBE: which tile's drawing changed the probed pixel, in the map's own pass)
						static int probeX = -2, probeY = -2;
						if (probeX == -2) { probeX = -1; if (const char *probe = getenv("OXC3D_ISO3D_PROBE")) sscanf(probe, "%d %d", &probeX, &probeY); }
						static Uint8 last = 0;
						static int lastTile[3] = {};
						if (probeX >= 0 && _maskPass == 0 && probeY >= 0 && probeX < surface->getWidth() && probeY < surface->getHeight())
						{
							const Uint8 now = ((const Uint8*)surface->getSurface()->pixels)[probeY * surface->getSurface()->pitch + probeX];
							if (now != last)
							{
								Log(LOG_INFO) << "PROBE map pixel " << (int)last << " -> " << (int)now << " by tile " << lastTile[0] << "," << lastTile[1] << "," << lastTile[2];
							}
							last = now;
							lastTile[0] = itX; lastTile[1] = itY; lastTile[2] = itZ;
						}
					}
					if (notePending) noteOverlay(noteX, noteY, noteTile * 16 + 14); // (the tile before: its cursor's front)
					notePending = false;
					const Uint32 tileKey = (Uint32)((itZ * _save->getMapSizeY() + itY) * _save->getMapSizeX() + itX);
					bool isUnitMovingNearby = movingUnit && positionInRangeXY(movingUnitPosition, mapPosition, 2);

					if (tile->isDiscovered(O_FLOOR))
					{
						tileShade = reShade(tile);
						obstacleShade = tileShade;
						if (_showObstacles)
						{
							if (tile->isObstacle())
							{
								obstacleShade = getShadePulseForFrame(tileShade, _animFrame);
							}
						}
					}
					else
					{
						tileShade = 16;
						obstacleShade = 16;
					}

					tileColor = tile->getMarkerColor();

					// Draw floor
					tmpSurface = tile->getSprite(O_FLOOR); if (_maskPass) tmpSurface = {}; // (OpenXcom3D: no terrain in the mask, see setMaskTarget)
					if (tmpSurface)
					{
						if (tile->getObstacle(O_FLOOR))
							Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y - tile->getYOffset(O_FLOOR), obstacleShade, false, _nvColor);
						else
							Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y - tile->getYOffset(O_FLOOR), tileShade, false, _nvColor);
					}

					auto* unit = tile->getUnit();

					// Draw cursor back
					if (_cursorType != CT_NONE && _selectorX > itX - _cursorSize && _selectorY > itY - _cursorSize && _selectorX < itX+1 && _selectorY < itY+1 && !_save->getBattleState()->getMouseOverIcons() && !cursorIn3D)
					{
						if (_camera->getViewLevel() == itZ)
						{
							if (_cursorType != CT_AIM)
							{
								if (unit && (unit->getVisible() || _save->getDebugMode()))
									frameNumber = halfAnimFrameRest; // yellow box
								else
									frameNumber = 0; // red box
							}
							else
							{
								if (unit && (unit->getVisible() || _save->getDebugMode()))
									frameNumber = 7 + halfAnimFrame; // yellow animated crosshairs
								else
									frameNumber = 6; // red static crosshairs
							}
							tmpSurface = _game->getMod()->getSurfaceSet("CURSOR.PCK")->getFrame(frameNumber);
							Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y, 0);
						}
						else if (_camera->getViewLevel() > itZ)
						{
							frameNumber = 2; // blue box
							tmpSurface = _game->getMod()->getSurfaceSet("CURSOR.PCK")->getFrame(frameNumber);
							Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y, 0);
						}
					}

					noteOverlay(screenPosition.x, screenPosition.y, tileKey * 16 + 2); // (3DIso: the cursor's back)
					noteX = screenPosition.x; noteY = screenPosition.y; noteTile = tileKey; notePending = true;
					if (isUnitMovingNearby)
					{
						// special handling for a moving unit in background of tile.
						constexpr static Position backPos[] =
						{
							Position(0, -1, 0),
							Position(-1, -1, 0),
							Position(-1, 0, 0),
						};

						for (size_t b = 0; b < std::size(backPos); ++b)
						{
							drawUnit(unitSprite, _save->getTile(mapPosition + backPos[b]), tile, screenPosition, topLayer);
						}
					}

					// Draw walls
					{
						if (!_maskPass)
						{
							drawWall(surface, tile, screenPosition, O_WESTWALL, obstacleShade, false);
							drawWall(surface, tile, screenPosition, O_NORTHWALL, obstacleShade, bool(tile->getSprite(O_WESTWALL)));
						}
						// Draw object
						tmpSurface = tile->getSprite(O_OBJECT); if (_maskPass) tmpSurface = {}; // (OpenXcom3D: no terrain in the mask, see setMaskTarget)
						if (tmpSurface)
						{
							if (tile->isBackTileObject(O_OBJECT))
							{
								if (tile->getObstacle(O_OBJECT))
									Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y - tile->getYOffset(O_OBJECT), obstacleShade, false, _nvColor);
								else
									Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y - tile->getYOffset(O_OBJECT), tileShade, false, _nvColor);
							}
						}
						// draw an item on top of the floor (if any)
						// (OpenXcom3D: not while a quick fall plays there: the body and what it dropped come once it's down)
						BattleItem* item = FirstPerson::quickFallOn(_save, tile) || _maskPass == 2 || (_maskPass == 3 && _overlayNoItems) ? nullptr : tile->getTopItem(); // (OpenXcom3D: and none in the mask without items)
						if (item)
						{
							// The body and its indicator share the same transient offset in
							// classic art and the original-angle 3DIso overlay (#336).
							const int floorY = screenPosition.y + tile->getTerrainLevel() - (int)FirstPerson::bodyDropLift(_save, item);
							itemSprite.draw(item,
								screenPosition.x,
								floorY,
								tileShade
							);
							const BattleUnit *body = item->getUnit();
							// 3DIso draws its own markers above the scene, once per tile (#360).
							if (_maskPass != 3 && (_anyIndicator || customIcons) && body && body->getStatus() == STATUS_UNCONSCIOUS && body->indicatorsAreEnabled())
							{
								Surface *mark = body->getFire() > 0 ? _burnIndicator : nullptr;
								if (!mark && body->getFatalWounds() > 0) mark = _woundIndicator;
								if (!mark && body->hasNegativeHealthRegen()) mark = _shockIndicator;
								if (!mark) mark = _stunIndicator;
								if (!modernIcons && mark)
									mark->blitNShade(surface, screenPosition.x, floorY, tileShade);
								else if (customIcons && Options::fpsDownedIcons > 0 && (Options::fpsDownedIcons == 2 ||
									(getCursorType() != CT_NONE && tile->getPosition() == Position(_selectorX, _selectorY, _camera->getViewLevel()))))
								{
									int states = HudIcons::OutCold;
									if (body->getFire() > 0) states |= HudIcons::Burning;
									if (body->getFatalWounds() > 0) states |= HudIcons::Bleeding;
									if (body->hasNegativeHealthRegen()) states |= HudIcons::Shock;
									HudIcons::downed(*surface, screenPosition.x + 16, floorY + 27, 1, states, _mapIconColors, _mapIconColors[5]);
								}
							}
						}
					}

					// (OpenXcom3D: a bullet's sprites on this tile, for the round and, beside it, the
					// other gun's round and a shotgun's pellets in flight, see ProjectileFlyBState)
					auto drawBullet = [&](const Projectile *bullet)
					{
						int begin = 0;
						int end = BULLET_SPRITES;
						int direction = 1;
						if (bullet->isReversed())
						{
							begin = BULLET_SPRITES - 1;
							end = -1;
							direction = -1;
						}

						for (int i = begin; i != end; i += direction)
						{
							tmpSurface = _projectileSet->getFrame(bullet->getParticle(i));
							if (tmpSurface)
							{
								Position voxelPos = bullet->getPosition(1-i);
								// draw shadow on the floor
								voxelPos.z = _save->getTileEngine()->castedShade(voxelPos);
								if (voxelPos.x / 16 == itX &&
									voxelPos.y / 16 == itY &&
									voxelPos.z / 24 == itZ &&
									_save->getTileEngine()->isVoxelVisible(voxelPos))
								{
									_camera->convertVoxelToScreen(voxelPos, &bulletPositionScreen);
									bulletPositionScreen.x -= tmpSurface.getWidth() / 2;
									bulletPositionScreen.y -= tmpSurface.getHeight() / 2;
									Surface::blitRaw(surface, tmpSurface, bulletPositionScreen.x, bulletPositionScreen.y, 16, false, _nvColor);
								}

								// draw bullet itself
								voxelPos = bullet->getPosition(1-i);
								if (voxelPos.x / 16 == itX &&
									voxelPos.y / 16 == itY &&
									voxelPos.z / 24 == itZ &&
									_save->getTileEngine()->isVoxelVisible(voxelPos))
								{
									_camera->convertVoxelToScreen(voxelPos, &bulletPositionScreen);
									bulletPositionScreen.x -= tmpSurface.getWidth() / 2;
									bulletPositionScreen.y -= tmpSurface.getHeight() / 2;
									Surface::blitRaw(surface, tmpSurface, bulletPositionScreen.x, bulletPositionScreen.y, 0, false, _nvColor);
								}
							}
						}
					};
					// check if we got bullet && it is in Field Of View
					if (_projectile && _projectileInFOV && !(_maskPass == 3 && _overlayNoShots)) // (3DIso: in 3D)
					{
						tmpSurface = nullptr;
						BattleItem* item = _projectile->getItem();
						if (item)
						{
							Position voxelPos = _projectile->getPosition();
							// draw shadow on the floor
							voxelPos.z = _save->getTileEngine()->castedShade(voxelPos);
							if (voxelPos.x / 16 >= itX &&
								voxelPos.y / 16 >= itY &&
								voxelPos.x / 16 <= itX+1 &&
								voxelPos.y / 16 <= itY+1 &&
								voxelPos.z / 24 == itZ &&
								_save->getTileEngine()->isVoxelVisible(voxelPos))
							{
								_camera->convertVoxelToScreen(voxelPos, &bulletPositionScreen);

								itemSprite.drawShadow(item,
									bulletPositionScreen.x - 16,
									bulletPositionScreen.y - 26
								);
							}

							voxelPos = _projectile->getPosition();
							// draw thrown object
							if (voxelPos.x / 16 >= itX &&
								voxelPos.y / 16 >= itY &&
								voxelPos.x / 16 <= itX+1 &&
								voxelPos.y / 16 <= itY+1 &&
								voxelPos.z / 24 == itZ &&
								_save->getTileEngine()->isVoxelVisible(voxelPos))
							{
								_camera->convertVoxelToScreen(voxelPos, &bulletPositionScreen);

								itemSprite.draw(item,
									bulletPositionScreen.x - 16,
									bulletPositionScreen.y - 26,
									tileShade
								);
							}
						}
						else
						{
							// draw bullet on the correct tile
							if (itX >= bulletLowX && itX <= bulletHighX && itY >= bulletLowY && itY <= bulletHighY)
							{
								drawBullet(_projectile);
							}
						}
					}
					// (OpenXcom3D: and the rounds flying beside it and the misses flying on after a shot,
					// each on the tiles it spans, as above)
					for (const BulletBeside &span : bulletsBeside)
					{
						if (_maskPass == 3 && _overlayNoShots) break; // (3DIso: drawn in 3D, as the shot itself)
						if (itX >= span.lowX && itX <= span.highX && itY >= span.lowY && itY <= span.highY)
						{
							drawBullet(span.bullet);
						}
					}

					//draw particle clouds
					int pixelMaskArray[] = { 0, 2, 1, 3 };
					SurfaceRaw<int> pixelMask(pixelMaskArray, 2, 2);
					const int vaporScreenOriginX = screenPosition.x + _spriteWidth / 2;
					const int vaporScreenOriginY = screenPosition.y + _spriteHeight - _spriteWidth / 2 + tile->getPosition().toVoxel().z;
					const Uint8* const transparetPtr = _transparencies->data();

					//draw particle clouds behind solder
					if (!_maskPass || _maskPass == 3) // (OpenXcom3D: none in the mask: they draw on the map itself, see setMaskTarget; 3DIso's overlay has them)
					for (const Particle& p : getVaporParticle(tile, 0))
					{
						int vaporX = vaporScreenOriginX + p.getOffsetX();
						int vaporY = vaporScreenOriginY + p.getOffsetY();
						auto transparetOffsets = transparetPtr
							+ (p.getColor() * Mod::TransparenciesOpacityLevels * Mod::TransparenciesPaletteColors)
							+ (p.getOpacity() * Mod::TransparenciesPaletteColors);

						ShaderDrawFunc(
							[&](Uint8& dest, int size)
							{
								if (p.getSize() <= size)
								{
									dest = transparetOffsets[dest];
								}
							},
							ShaderSurface(this),
							ShaderMove(pixelMask, vaporX, vaporY)
						);
					}

					noteOverlay(screenPosition.x, screenPosition.y, tileKey * 16 + 9); // (3DIso: its items and the clouds behind its unit)
					unit = tile->getUnit();
					// Draw soldier from this tile, below or above
					drawUnit(unitSprite, tile, tile, screenPosition, topLayer, isUnitMovingNearby ? movingUnit : nullptr);

					if (isUnitMovingNearby)
					{
						// special handling for a moving unit in foreground of tile.
						constexpr static Position frontPos[] =
						{
							Position(-1, +1, 0),
							Position(0, +1, 0),
							Position(+1, +1, 0),
							Position(+1, 0, 0),
							Position(+1, -1, 0),
						};

						for (size_t f = 0; f < std::size(frontPos); ++f)
						{
							drawUnit(unitSprite, _save->getTile(mapPosition + frontPos[f]), tile, screenPosition, topLayer);
						}
					}

					// Draw smoke/fire
					if (tile->getSmoke() && tile->isDiscovered(O_FLOOR) && !(_maskPass && _maskPass != 3 && !tile->getFire()) && !(_maskPass == 3 && _overlayNoSmoke)) // (OpenXcom3D: fire in the mask, not smoke; 3DIso: in 3D)
					{
						frameNumber = 0;
						int shade = 0;
						if (!tile->getFire())
						{
							if (_save->getDepth() > 0)
							{
								frameNumber += Mod::UNDERWATER_SMOKE_OFFSET;
							}
							else
							{
								frameNumber += Mod::SMOKE_OFFSET;
							}
							if (Mod::EXTENDED_SMOKE_OFFSET == 0)
							{
								frameNumber += int(floor((tile->getSmoke() / 6.0) - 0.1)); // see http://www.ufopaedia.org/images/c/cb/Smoke.gif
							}
							else if (Mod::EXTENDED_SMOKE_OFFSET == 1)
							{
								frameNumber += int(floor((tile->getSmoke() / 6.0) - 0.1)) * 4;
							}
							else // if (Mod::EXTENDED_SMOKE_OFFSET == 2)
							{
								frameNumber += (tile->getSmoke() - 1) / 5 * 4;
							}
							shade = tileShade;
						}

						if (halfAnimFrame + tile->getAnimationOffset() > 3)
						{
							frameNumber += halfAnimFrame + tile->getAnimationOffset() - 4;
						}
						else
						{
							frameNumber += halfAnimFrame + tile->getAnimationOffset();
						}
						tmpSurface = _game->getMod()->getSurfaceSet("SMOKE.PCK")->getFrame(frameNumber);
						Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y, shade, false, _nvColor);
					}

					//draw particle clouds on front of solder
					if (!_maskPass || _maskPass == 3) // (OpenXcom3D: none in the mask: they draw on the map itself, see setMaskTarget; 3DIso's overlay has them)
					for (const Particle& p : getVaporParticle(tile, topLayer ? 3 : 1))
					{
						int vaporX = vaporScreenOriginX + p.getOffsetX();
						int vaporY = vaporScreenOriginY + p.getOffsetY();
						auto transparetOffsets = transparetPtr
							+ (p.getColor() * Mod::TransparenciesOpacityLevels * Mod::TransparenciesPaletteColors)
							+ (p.getOpacity() * Mod::TransparenciesPaletteColors);

						ShaderDrawFunc(
							[&](Uint8& dest, int size)
							{
								if (p.getSize() <= size)
								{
									dest = transparetOffsets[dest];
								}
							},
							ShaderSurface(this),
							ShaderMove(pixelMask, vaporX, vaporY)
						);
					}

					// Draw Path Preview
					if (previewArrows && tile->getPreview() != -1 && tile->isDiscovered(O_FLOOR) && !(_maskPass == 3 && _overlayNoMarks))
					{
						if (itZ > 0 && tile->hasNoFloor(_save))
						{
							tmpSurface = _game->getMod()->getSurfaceSet("Pathfinding")->getFrame(11);
							if (tmpSurface)
							{
								Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y+2, 0, false, tile->getMarkerColor());
							}
						}
						tmpSurface = _game->getMod()->getSurfaceSet("Pathfinding")->getFrame(tile->getPreview());
						if (tmpSurface)
						{
							Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y + tile->getTerrainLevel(), 0, false, tileColor);
						}
					}

					noteOverlay(screenPosition.x, screenPosition.y, tileKey * 16 + 11); // (3DIso: its smoke, fire and clouds in front, the path's arrow)
					{
						// Draw object
						tmpSurface = tile->getSprite(O_OBJECT); if (_maskPass) tmpSurface = {}; // (OpenXcom3D: no terrain in the mask, see setMaskTarget)
						if (tmpSurface)
						{
							if (!tile->isBackTileObject(O_OBJECT))
							{
								if (tile->getObstacle(O_OBJECT))
									Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y - tile->getYOffset(O_OBJECT), obstacleShade, false, _nvColor);
								else
									Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y - tile->getYOffset(O_OBJECT), tileShade, false, _nvColor);
							}
						}
					}
					// Draw cursor front
					// (3DIso research: with its own cursor, the accuracy's number still the map's, in its overlay)
					if (_cursorType != CT_NONE && _selectorX > itX - _cursorSize && _selectorY > itY - _cursorSize && _selectorX < itX+1 && _selectorY < itY+1 && !_save->getBattleState()->getMouseOverIcons())
					{
						if (_camera->getViewLevel() == itZ)
						{
							if (_cursorType != CT_AIM)
							{
								if (unit && (unit->getVisible() || _save->getDebugMode()))
									frameNumber = 3 + halfAnimFrameRest; // yellow box
								else
									frameNumber = 3; // red box
							}
							else
							{
								if (unit && (unit->getVisible() || _save->getDebugMode()))
									frameNumber = 7 + halfAnimFrame; // yellow animated crosshairs
								else
									frameNumber = 6; // red static crosshairs
							}
							tmpSurface = _game->getMod()->getSurfaceSet("CURSOR.PCK")->getFrame(frameNumber);
							if (!cursorIn3D) Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y, 0);

							if (_cursorType >= CT_AIM)
							{
								const auto info = getCursorInfo(_cursorType, tile);
								if (!info.text.empty())
								{
									_txtAccuracy->setColor(info.color);
									_txtAccuracy->setText(info.text);
									_txtAccuracy->draw();
									_txtAccuracy->blitNShade(surface, screenPosition.x, screenPosition.y, 0);
								}
								// In classic iso the extra cursor frame would cover the Alt readout or the range warning.
								const bool special = _cursorType == CT_THROW || (_cursorType > CT_AIM && !info.outOfRange);
								if (special && !_isAltPressed && !cursorIn3D)
								{
									static const int frame[] = { 0, 0, 0, 11, 13, 15 };
									tmpSurface = _game->getMod()->getSurfaceSet("CURSOR.PCK")->getFrame(frame[_cursorType] + (_animFrame / 4) % 2);
									Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y, 0);
								}
							}
						}
						else if (_camera->getViewLevel() > itZ)
						{
							frameNumber = 5; // blue box
							tmpSurface = _game->getMod()->getSurfaceSet("CURSOR.PCK")->getFrame(frameNumber);
							if (!cursorIn3D) Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y, 0); // (3DIso: its own)
						}
					}

					// Draw waypoints if any on this tile
					int waypid = 1;
					int waypXOff = 2;
					int waypYOff = 2;

					for (const auto& waypoint : _waypoints)
					{
						if (waypoint == mapPosition && !(_maskPass == 3 && _overlayNoMarks)) // (3DIso: its own, see FirstPersonView::drawIsoLayer)
						{
							if (waypXOff == 2 && waypYOff == 2)
							{
								tmpSurface = _game->getMod()->getSurfaceSet("CURSOR.PCK")->getFrame(7);
								Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y, 0);
							}
							if (_save->getBattleGame()->getCurrentAction()->type == BA_LAUNCH || _save->getBattleGame()->getCurrentAction()->sprayTargeting)
							{
								_numWaypid->setValue(waypid);
								_numWaypid->setBordered(true); // OXCE, not configurable
								_numWaypid->draw();
								_numWaypid->blitNShade(surface, screenPosition.x + waypXOff, screenPosition.y + waypYOff, 0);

								waypXOff += waypid > 9 ? 10 : 6; // OXCE
								if (waypXOff >= 26)
								{
									waypXOff = 2;
									waypYOff += 8;
								}
							}
						}
						waypid++;
					}
				}
			}
		}
	}
	if (notePending) noteOverlay(noteX, noteY, noteTile * 16 + 14); // (3DIso: the last tile's front)
	if (pathfinderTurnedOn && !(_maskPass == 3 && _overlayNoMarks)) // (3DIso: its own, see FirstPersonView::drawIsoLayer)
	{
		if (_numWaypid)
		{
			_numWaypid->setBordered(true); // give it a border for the pathfinding display, makes it more visible on snow, etc.
		}
		for (int itZ = beginZ; itZ <= endZ; itZ++)
		{
			for (int itX = beginX; itX <= endX; itX++)
			{
				for (int itY = beginY; itY <= endY; itY++)
				{
					mapPosition = Position(itX, itY, itZ);
					_camera->convertMapToScreen(mapPosition, &screenPosition);
					screenPosition += _camera->getMapOffset();

					// only render cells that are inside the surface
					if (screenPosition.x > -_spriteWidth && screenPosition.x < surface->getWidth() + _spriteWidth &&
						screenPosition.y > -_spriteHeight && screenPosition.y < surface->getHeight() + _spriteHeight )
					{
						tile = _save->getTile(mapPosition);
						if (!tile || !tile->isDiscovered(O_FLOOR) || tile->getPreview() == -1)
							continue;
						int adjustment = -tile->getTerrainLevel();
						if (previewArrows)
						{
							if (itZ > 0 && tile->hasNoFloor(_save))
							{
								tmpSurface = _game->getMod()->getSurfaceSet("Pathfinding")->getFrame(23);
								if (tmpSurface)
								{
									Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y+2, 0, false, tile->getMarkerColor());
								}
							}
							int overlay = tile->getPreview() + 12;
							tmpSurface = _game->getMod()->getSurfaceSet("Pathfinding")->getFrame(overlay);
							if (tmpSurface)
							{
								Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y - adjustment, 0, false, tile->getMarkerColor());
							}
						}

						if ((previewTu || previewEnergy) && (tile->getTUMarker() > -1 || tile->getEnergyMarker() > -1))
						{
							int off = tile->getTUMarker() > 9 ? 5 : 3;
							int offE = tile->getEnergyMarker() > 9 ? 5 : 3;
							int mcolor = previewArrows ? 0 : tile->getMarkerColor();
							if (previewArrows)
							{
								adjustment += 7;
							}
							if (_save->getSelectedUnit() && _save->getSelectedUnit()->isBigUnit())
							{
								adjustment += 1;
								if (!previewArrows)
								{
									adjustment += 7;
								}
							}
							if (previewTu)
							{
								_numWaypid->setValue(tile->getTUMarker());
								_numWaypid->draw();
								if (previewEnergy)
								{
									// TU
									_numWaypid->blitNShade(surface, screenPosition.x + 16 - off, screenPosition.y + (22 - adjustment), 0, false, mcolor);
									// and Energy
									_numWaypid->setValue(tile->getEnergyMarker());
									_numWaypid->draw();
									_numWaypid->blitNShade(surface, screenPosition.x + 16 - offE, screenPosition.y + (29 - adjustment), 0, false, mcolor);
								}
								else
								{
									// only TU
									_numWaypid->blitNShade(surface, screenPosition.x + 16 - off, screenPosition.y + (29 - adjustment), 0, false, mcolor);
								}
							}
							else if (previewEnergy)
							{
								// only Energy
								_numWaypid->setValue(tile->getEnergyMarker());
								_numWaypid->draw();
								_numWaypid->blitNShade(surface, screenPosition.x + 16 - offE, screenPosition.y + (29 - adjustment), 0, false, mcolor);
							}
						}
					}
				}
			}
		}
		if (_numWaypid)
		{
			_numWaypid->setBordered(false); // make sure we remove the border in case it's being used for missile waypoints.
		}
	}

	auto* selectedUnit = _save->getSelectedUnit();
	_arrowShown = false;
	if (selectedUnit && (_save->getSide() == FACTION_PLAYER || _save->getDebugMode()) && selectedUnit->getPosition().z <= _camera->getViewLevel())
	{
		_camera->convertMapToScreen(selectedUnit->getPosition(), &screenPosition);
		Position offset = calculateWalkingOffset(selectedUnit).ScreenOffset;
		if (selectedUnit->isBigUnit())
		{
			offset.y += 4;
		}
		offset.y += Position::TileZ - (selectedUnit->getHeight() + selectedUnit->getFloatHeight());
		if (selectedUnit->isKneeled())
		{
			offset.y -= 2;
		}
		_arrowAt[0] = screenPosition.x + offset.x + (_spriteWidth / 2) - (_arrow->getWidth() / 2);
		_arrowAt[1] = screenPosition.y + offset.y - _arrow->getHeight() + getArrowBobForFrame(_animFrame);
		_arrowShown = this->getCursorType() != CT_NONE;
		if (this->getCursorType() != CT_NONE && !(_maskPass == 3 && _overlayNoMarks))
		{
			const Position cameraOffset = _camera->getMapOffset();
			const int x = _arrowAt[0] + cameraOffset.x, y = _arrowAt[1] + cameraOffset.y;
			if (modernIcons) HudIcons::arrow(*surface, x + 4, y + 8, 1.0, _mapIconColors[6], _mapIconColors[7]);
			else _arrow->blitNShade(surface, x, y, 0);
		}
	}

	// The straight 3DIso view uses this same overlay. Rotated views project
	// the contacts themselves. Keep alternate terrain masks free of UI.
	if (_isAltPressed && _save->getSide() == FACTION_PLAYER && _cursorType != CT_NONE)
	{
		if (!_maskPass || _maskPass == 3)
		{
			forEachScannerContact([&](const Position &anchor, int delta) {
				Position point;
				_camera->convertVoxelToScreen(anchor, &point);
				HudIcons::scanner(*surface, point.x, point.y, 1, delta);
			});
		}
		for (const auto *unit : *_save->getUnits())
		{
			if (unit->getCustomMarker() <= 0 || unit->getFaction() != FACTION_PLAYER || unit->isOut()) continue;
			Position at = unit->getPosition();
			at.z = _camera->getViewLevel();
			_camera->convertMapToScreen(at, &screenPosition);
			screenPosition += _camera->getMapOffset();
			const int offsetY = Position::TileZ - unit->getHeight() - unit->getFloatHeight()
				+ (unit->isBigUnit() ? 4 : 0) - (unit->isKneeled() ? 2 : 0);
			Surface::blitRaw(surface, _arrow,
				screenPosition.x + _spriteWidth / 2 - _arrow->getWidth() / 2,
				screenPosition.y + offsetY - _arrow->getHeight() + getArrowBobForFrame(_animFrame),
				0, false, _isTFTD ? ArrowColorsTFTD[unit->getCustomMarker() % 4] : ArrowColorsUFO[unit->getCustomMarker() % 4]);
		}
	}
	delete _numWaypid;

	// Draw craft deployment preview arrows
	if (_isAltPressed && _save->isPreview() && this->getCursorType() != CT_NONE)
	{
		for (auto& pos : _save->getCraftTiles())
		{
			if (pos.z == _camera->getViewLevel())
			{
				_camera->convertMapToScreen(pos, &screenPosition);
				screenPosition += _camera->getMapOffset();
				screenPosition.y += 2; // based on vanilla soldier standHeight
				_arrow->blitNShade(
					surface,
					screenPosition.x + (_spriteWidth / 2) - (_arrow->getWidth() / 2),
					screenPosition.y - _arrow->getHeight() + getArrowBobForFrame(_animFrame),
					0);
			}
		}
	}

	// check if we got big explosions
	if (_explosionInFOV)
	{
		// big explosions cause the screen to flash as bright as possible before any explosions are actually drawn.
		// this causes everything to look like EGA for a single frame.
		if (_flashScreen)
		{
			for (int x = 0, y = 0; x < surface->getWidth() && y < surface->getHeight();)
			{
				Uint8 pixel = surface->getPixel(x, y);
				if (pixel)
				{
					pixel = (pixel & 0xF0) + 1; //avoid 0 pixel
					surface->setPixelIterative(&x, &y, pixel);
				}
			}
			_flashScreen = false;
		}
		else if (!(_maskPass == 3 && _overlayNoShots)) // (3DIso: in 3D)
		{
			for (const auto* explosion : _explosions)
			{
				if (!isImpactVisible(explosion)) continue;
				_camera->convertVoxelToScreen(explosion->getPosition(), &bulletPositionScreen);
				if (explosion->isBig())
				{
					if (explosion->getCurrentFrame() >= 0)
					{
						tmpSurface = _game->getMod()->getSurfaceSet("X1.PCK")->getFrame(explosion->getCurrentFrame());
						Surface::blitRaw(surface, tmpSurface, bulletPositionScreen.x - (tmpSurface.getWidth() / 2), bulletPositionScreen.y - (tmpSurface.getHeight() / 2), 0, false, _nvColor);
					}
				}
				else if (explosion->isHit())
				{
					tmpSurface = _game->getMod()->getSurfaceSet("HIT.PCK")->getFrame(explosion->getCurrentFrame());
					Surface::blitRaw(surface, tmpSurface, bulletPositionScreen.x - 15, bulletPositionScreen.y - 25, 0, false, _nvColor);
				}
				else
				{
					tmpSurface = _game->getMod()->getSurfaceSet("SMOKE.PCK")->getFrame(explosion->getCurrentFrame());
					Surface::blitRaw(surface, tmpSurface, bulletPositionScreen.x - 15, bulletPositionScreen.y - 15, 0, false, _nvColor);
				}
			}
		}
	}

	if (!_maskPass || (_maskPass == 3 && !_overlayNoShots))
	{
		// Recheck sight on redraw, even while a flash is fading.
		for (const auto &spark : _sparks)
		{
			if (!spark.active() || spark.point.toTile().z != _camera->getViewLevel())
				continue;
			const auto *sparkTile = _save->getTile(spark.point.toTile());
			if (!sparkTile || !sparkTile->getVisible())
				continue;
			Position pos;
			_camera->convertVoxelToScreen(spark.point, &pos);
			spark.draw(surface, pos);
		}
	}
	FirstPerson::drawMapDamageNumbers(_save->getBattleState(), surface, _camera); // (OpenXcom3D: setting "Damage numbers")

	surface->unlock();
}

// Paint marks as part of the wall, behind foreground objects, units and
// smoke. Never edit the shared terrain sprite.
void Map::drawWall(Surface *surface, Tile *tile, Position origin, TilePart face, int obstacleShade, bool half)
{
	const auto sprite = tile->getSprite(face);
	if (!sprite)
		return;
	const int shade = tile->getObstacle(face) ? obstacleShade : getWallShade(face, tile);
	const int top = origin.y - tile->getYOffset(face);
	Surface::blitRaw(surface, sprite, origin.x, top, shade, half, _nvColor);
	if (!tile->getVisible() || shade >= 15)
		return;
	const auto *marks = _save->getWallMarks(tile->getPosition(), face);
	if (!marks)
		return;

	// Stay inside the painted face, including cutouts and half walls.
	auto dot = [&](int x, int y, int delta)
	{
		const int u = x - origin.x, v = y - top;
		if (u < (half ? sprite.getWidth() / 2 : 0) || u >= sprite.getWidth()
			|| v < 0 || v >= sprite.getHeight() || !sprite.getBuffer()[v * sprite.getPitch() + u])
			return;
		const int color = surface->getPixel(x, y);
		const int intensity = std::clamp((color & 15) + delta, 1, 15);
		surface->setPixel(x, y, (color & 0xf0) + intensity);
	};
	for (const auto &[voxel, beam] : *marks)
	{
		if (voxel.toTile() != tile->getPosition())
			continue;
		Position pos;
		_camera->convertVoxelToScreen(voxel, &pos);
		// A slug chips one bright edge. A beam chars the whole rim.
		dot(pos.x, pos.y, 15);
		dot(pos.x - 1, pos.y, beam ? 5 : -3);
		dot(pos.x, pos.y + 1, beam ? 6 : 3);
		if (beam)
		{
			dot(pos.x + 1, pos.y, 4);
			dot(pos.x, pos.y - 1, 5);
		}
	}
}

void Map::Spark::draw(Surface *surface, Position pos) const
{
	// Use only the original yellow-to-brown palette ramp. No combat RNG.
	auto dot = [&](int x, int y, int shade)
	{
		surface->setPixel(pos.x + x, pos.y + y, Palette::blockOffset(1) + shade);
	};
	if (type == SparkType::Entry)
	{
		// Keep unit and floor hits small.
		dot(0, 0, 1 + frame * 3);
		if (!frame)
		{
			dot(-1, 0, 4);
			dot(0, -1, 4);
		}
		return;
	}
	// Hold the gold highlights for the first half, then cool to ochre.
	constexpr int fade[WallFrames] = {0, 0, 0, 1, 3, 6};
	const int shadeOffset = fade[frame];
	if (type == SparkType::Exit)
	{
		// Rotate three short streaks into the outgoing shot's direction.
		auto fleck = [&](int along, int across, int shade)
		{
			dot((along * dx - across * dy) / 8, (along * dy + across * dx) / 8, shadeOffset + shade);
		};
		const int reach = 2 + 2 * frame;
		fleck(reach, 0, 0);
		fleck(reach - 1, 0, 3);
		fleck(reach - 2, -2 - frame, 4);
		fleck(reach - 1, -2 - frame, 1);
		fleck(1 + frame, 2 + frame, 0);
		fleck(1 + frame, 1 + frame, 4);
		if (!frame)
			dot(0, 0, 1);
		return;
	}

	// Rotate a quarter of the rim. Digits are palette shades, spaces let
	// the wall show through as the hot centre opens into broken arcs.
	static constexpr char rim[WallFrames][7][8] = {
		{"0013", "013", "131", "3"},
		{"0 013", "  02", "003", "12", "3"},
		{"   01", "  502", "  21", " 01  2", "1    4"},
		{"    20", "    10", "   41", "   2", " 02", "1"},
		{"     2", "     01", "    20", "", " 4  1", " 01"},
		{"", "      3", "      1", "", "    2", " 4", " 01"}
	};
	for (int y = 0; y < 7; ++y)
	{
		const char *row = rim[frame][y];
		for (int x = 0; row[x]; ++x)
		{
			if (row[x] == ' ')
				continue;
			const int shade = shadeOffset + (row[x] - '0');
			dot(x, y, shade);
			dot(-y, x, shade);
			dot(-x, -y, shade);
			dot(y, -x, shade);
		}
	}
	if (type == SparkType::Breach)
	{
		// A broken panel throws larger fragments in falling arcs.
		const int spread = 2 + 2 * frame;
		const int fall = frame * (frame - 1) / 2;
		for (int side : {-1, 1})
		{
			const int y = fall - 2 + side * frame / 2;
			dot(side * spread, y, shadeOffset + 1);
			dot(side * (spread - 1), y + 1, shadeOffset + 4);
			dot(side * spread, y + 1, shadeOffset + 9);
			dot(side * (frame + 2), 3 + fall, shadeOffset + 1);
			dot(side * (frame + 3), 3 + fall, shadeOffset + 5);
			dot(side * (frame + 2), 4 + fall, shadeOffset + 8);
		}
		if (!frame)
			dot(0, 0, 1);
	}
}

bool Map::addPiercingSpark(Position point, SparkType type, Position travel)
{
	const auto *tile = _save->getTile(point.toTile());
	if (!tile || !tile->getVisible())
		return false;

	// Cluster nearby pellet flashes without restarting their clocks. Never
	// combine across tiles, where visibility can change independently.
	const Uint32 now = SDL_GetTicks();
	for (const auto &spark : _sparks)
	{
		if (spark.type == type && spark.active() && now - spark.start < 2 * SparkFrameMs
			&& spark.point.toTile() == point.toTile() && Position::distanceSq(spark.point, point) <= 16)
			return true;
	}

	auto &spark = _sparks[_nextSpark];
	spark = {point, travel, now, 0, type};
	if (type == SparkType::Exit)
	{
		// Project the flight vector once using the map's 2:1 isometric axes.
		const int x = 2 * (travel.x - travel.y);
		const int y = travel.x + travel.y - 2 * travel.z;
		const int length = std::max(std::abs(x), std::abs(y));
		spark.dx = length ? 8 * x / length : 0;
		spark.dy = length ? 8 * y / length : -8;
	}
	_nextSpark = (_nextSpark + 1) % MaxSparks;
	invalidate();
	return true;
}

/**
 * Handles mouse presses on the map.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Map::mousePress(Action *action, State *state)
{
	InteractiveSurface::mousePress(action, state);
	_camera->mousePress(action, state);
}

/**
 * Handles mouse releases on the map.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Map::mouseRelease(Action *action, State *state)
{
	InteractiveSurface::mouseRelease(action, state);
	_camera->mouseRelease(action, state);
}

/**
 * Handles keyboard presses on the map.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Map::keyboardPress(Action *action, State *state)
{
	InteractiveSurface::keyboardPress(action, state);
	_camera->keyboardPress(action, state);
}

/**
 * Handles map vision toggle mode.
 */

void Map::enableNightVision()
{
	_nightVisionOn = true;
	_debugVisionMode = 0;
	persistToggles();
}

void Map::toggleNightVision()
{
	_nightVisionOn = !_nightVisionOn;
	_debugVisionMode = 0;
	persistToggles();
}

void Map::toggleDebugVisionMode()
{
	_debugVisionMode = (_debugVisionMode + 1) % 3;
	_nightVisionOn = false;
	persistToggles();
}

void Map::persistToggles()
{
	if (Options::oxceToggleNightVisionType == 2)
	{
		// persisted per campaign
		_game->getSavedGame()->setToggleNightVision(_nightVisionOn);
	}
	else if (Options::oxceToggleNightVisionType == 1)
	{
		// persisted per battle
		_save->setToggleNightVision(_nightVisionOn);
	}

	if (Options::oxceToggleBrightnessType == 2)
	{
		// persisted per campaign
		_game->getSavedGame()->setToggleBrightness(_debugVisionMode);
	}
	else if (Options::oxceToggleBrightnessType == 1)
	{
		// persisted per battle
		_save->setToggleBrightness(_debugVisionMode);
	}

	_save->setToggleBrightnessTemp(_debugVisionMode);
}

/**
 * Handles fade-in and fade-out shade modification
 * @param original tile/item/unit shade
 */

int Map::reShade(Tile *tile) const
{
	// when modders just don't know where to stop...
	if (_debugVisionMode > 0)
	{
		if (_debugVisionMode == 1)
		{
			// Reaver's tests
			return tile->getShade() / 2;
		}
		// Meridian's debug helper
		return 0;
	}

	// no night vision
	if (_nvColor == 0)
	{
		return tile->getShade();
	}

	// already bright enough
	if ((tile->getShade() <= NIGHT_VISION_SHADE))
	{
		return tile->getShade();
	}

	// hybrid night vision (local)
	for (const auto* bu : *_save->getUnits())
	{
		if (bu->getFaction() == FACTION_PLAYER && !bu->isOut())
		{
			if (Position::distance2dSq(tile->getPosition(), bu->getPosition()) <= bu->getMaxViewDistanceAtDarkSquared())
			{
				return tile->getShade() > _fadeShade ? _fadeShade : tile->getShade();
			}
		}
	}

	// hybrid night vision (global)
	return std::min(+NIGHT_VISION_MAX_SHADE, tile->getShade());
}

int Map::reShadeMinimap(int maxShade) const
{
	if (_debugVisionMode > 0)
	{
		if (_debugVisionMode == 1)
		{
			return maxShade / 2;
		}
		return 0;
	}

	if (_nvColor == 0)
	{
		return maxShade;
	}

	return std::min(+NIGHT_VISION_MAX_SHADE / 2, maxShade);
}

/**
 * Handles keyboard releases on the map.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Map::keyboardRelease(Action *action, State *state)
{
	InteractiveSurface::keyboardRelease(action, state);
	_camera->keyboardRelease(action, state);
}

/**
 * Handles mouse over events on the map.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Map::mouseOver(Action *action, State *state)
{
	InteractiveSurface::mouseOver(action, state);
	_camera->mouseOver(action, state);
	_mouseX = (int)action->getAbsoluteXMouse();
	_mouseY = (int)action->getAbsoluteYMouse();
	setSelectorPosition(_mouseX, _mouseY);
}


/**
 * Sets the selector to a certain tile on the map.
 * @param mx mouse x position.
 * @param my mouse y position.
 */
void Map::setSelectorPosition(int mx, int my)
{
	int oldX = _selectorX, oldY = _selectorY;
	if (_selectorTransform) _selectorTransform(mx, my); // (3DIso research: its picture zoomed or turned)

	_camera->convertScreenToMap(mx, my + _spriteHeight/4, &_selectorX, &_selectorY);

	if (oldX != _selectorX || oldY != _selectorY)
	{
		_redraw = true;
	}
}

/**
 * Handles animating tiles. 8 Frames per animation.
 * @param redraw Redraw the battlescape?
 */
void Map::animate(bool redraw)
{
	_save->nextAnimFrame();
	_animFrame = _save->getAnimFrame();

	// random ambient sounds
	{
		if (!_save->getAmbienceRandom().empty())
		{
			_save->decreaseCurrentAmbienceDelay();
			if (_save->getCurrentAmbienceDelay() <= 0)
			{
				_save->resetCurrentAmbienceDelay();
				_save->playRandomAmbientSound();
			}
		}
	}

	// animate tiles
	for (int i = 0; i < _save->getMapSizeXYZ(); ++i)
	{
		_save->getTile(i)->animate();
	}

	// animate vapor
	for (auto i : Collections::rangeValueLess(_vaporParticles.size()))
	{
		auto& v = _vaporParticles[i];
		int posX = i % _camera->getMapSizeX();
		int posY = i / _camera->getMapSizeX();

		Collections::removeIf(
			v,
			[&](Particle& p)
			{
				if (p.animate())
				{
					Position tileOffset = p.updateScreenPosition();
					if (tileOffset != Position(0,0,0))
					{
						addVaporParticle(Position(posX,posY,0) + tileOffset, p);
						return true;
					}
					return false;
				}
				else
				{
					return true;
				}
			}
		);
	}

	// init vapor vector
	for (auto i : Collections::rangeValueLess(_vaporParticlesInit.size()))
	{
		auto& vi = _vaporParticlesInit[i];
		auto& vDest = _vaporParticles[i];
		if (vi.empty())
		{
			continue;
		}

		if (vDest.empty())
		{
			vi.swap(vDest);
		}
		else
		{
			vDest.insert(std::begin(vDest), std::begin(vi), std::end(vi));
		}


		Collections::removeAll(vi);
	}

	for (auto& tilePar : _vaporParticles)
	{
		if (tilePar.empty())
		{
			Collections::removeAll(tilePar);
		}
		else
		{
			std::sort(std::begin(tilePar), std::end(tilePar), [](const Particle& a, const Particle& b){ return a.getLayerZ() < b.getLayerZ(); });
		}
	}

	// animate certain units (large flying units have a propulsion animation)
	for (auto* bu : *_save->getUnits())
	{
		const Position pos = bu->getPosition();

		// skip units that do not have position
		if (pos == TileEngine::invalid)
		{
			continue;
		}

		if (_save->getDepth() > 0)
		{
			bu->setFloorAbove(false);

			// make sure this unit isn't obscured by the floor above him, otherwise it looks weird.
			if (_camera->getViewLevel() > pos.z)
			{
				for (int z = std::min(_camera->getViewLevel(), _save->getMapSizeZ() - 1); z != pos.z; --z)
				{
					if (!_save->getTile(Position(pos.x, pos.y, z))->hasNoFloor(0))
					{
						bu->setFloorAbove(true);
						break;
					}
				}
			}
		}

		bu->breathe();
	}

	if (redraw) _redraw = true;
}

/**
 * Draws the rectangle selector.
 * @param pos Pointer to a position.
 */
void Map::getSelectorPosition(Position *pos) const
{
	pos->x = _selectorX;
	pos->y = _selectorY;
	pos->z = _camera->getViewLevel();
}

/**
 * Calculates the offset of a soldier, when it is walking in the middle of 2 tiles.
 * @param unit Pointer to BattleUnit.
 * @param offset Pointer to the offset to return the calculation.
 */
UnitWalkingOffset Map::calculateWalkingOffset(const BattleUnit *unit) const
{
	UnitWalkingOffset result = { };

	int offsetX[8] = { 1, 1, 1, 0, -1, -1, -1, 0 };
	int offsetY[8] = { 1, 0, -1, -1, -1, 0, 1, 1 };
	int phase = unit->getWalkingPhase() + unit->getDiagonalWalkingPhase();
	int dir = unit->getDirection();
	int midphase = 4 + 4 * (dir % 2);
	int endphase = 8 + 8 * (dir % 2);
	int size = unit->getArmor()->getSize();

	result.ScreenOffset.x = 0;
	result.ScreenOffset.y = 0;

	if (size > 1)
	{
		if (dir < 1 || dir > 5)
			midphase = endphase;
		else if (dir == 5)
			midphase = 12;
		else if (dir == 1)
			midphase = 5;
		else
			midphase = 1;
	}
	if (unit->getVerticalDirection())
	{
		midphase = 4;
		endphase = 8;
	}
	else if ((unit->getStatus() == STATUS_WALKING || unit->getStatus() == STATUS_FLYING))
	{
		if (phase < midphase)
		{
			result.ScreenOffset.x = phase * 2 * offsetX[dir];
			result.ScreenOffset.y = - phase * offsetY[dir];
		}
		else
		{
			result.ScreenOffset.x = (phase - endphase) * 2 * offsetX[dir];
			result.ScreenOffset.y = - (phase - endphase) * offsetY[dir];
		}
	}

	result.NormalizedMovePhase = endphase == 16 ? phase : phase * 2;

	// If we are walking in between tiles, interpolate it's terrain level.
	if (unit->getStatus() == STATUS_WALKING || unit->getStatus() == STATUS_FLYING)
	{
		const Position posCurr = unit->getPosition();
		const Position posDest = unit->getDestination();
		const Position posLast = unit->getLastPosition();
		if (phase < midphase)
		{
			int fromLevel = getTerrainLevel(posCurr, size);
			int toLevel = getTerrainLevel(posDest, size);
			if (posCurr.z > posDest.z)
			{
				// going down a level, so toLevel 0 becomes +24, -8 becomes  16
				toLevel += Position::TileZ*(posCurr.z - posDest.z);
			}
			else if (posCurr.z < posDest.z)
			{
				// going up a level, so toLevel 0 becomes -24, -8 becomes -16
				toLevel = -Position::TileZ*(posDest.z - posCurr.z) + abs(toLevel);
			}
			result.TerrainLevelOffset = Interpolate(fromLevel, toLevel, phase, endphase);
		}
		else
		{
			// from phase 4 onwards the unit behind the scenes already is on the destination tile
			// we have to get it's last position to calculate the correct offset
			int fromLevel = getTerrainLevel(posLast, size);
			int toLevel = getTerrainLevel(posDest, size);
			if (posLast.z > posDest.z)
			{
				// going down a level, so fromLevel 0 becomes -24, -8 becomes -32
				fromLevel -= Position::TileZ*(posLast.z - posDest.z);
			}
			else if (posLast.z < posDest.z)
			{
				// going up a level, so fromLevel 0 becomes +24, -8 becomes 16
				fromLevel = Position::TileZ*(posDest.z - posLast.z) - abs(fromLevel);
			}
			result.TerrainLevelOffset = Interpolate(fromLevel, toLevel, phase, endphase);
		}
	}
	else
	{
		result.TerrainLevelOffset = getTerrainLevel(unit->getPosition(), size);
	}
	result.ScreenOffset.y += result.TerrainLevelOffset;
	return result;
}


/**
  * Terrainlevel goes from 0 to -24. For a larger sized unit, we need to pick the highest terrain level, which is the lowest number...
  * @param pos Position.
  * @param size Size of the unit we want to get the level from.
  * @return terrainlevel.
  */
int Map::getTerrainLevel(const Position& pos, int size) const
{
	int lowestlevel = 0;

	for (int x = 0; x < size; x++)
	{
		for (int y = 0; y < size; y++)
		{
			int l = _save->getTile(pos + Position(x,y,0))->getTerrainLevel();
			if (l < lowestlevel)
				lowestlevel = l;
		}
	}

	return lowestlevel;
}

/**
 * Sets the 3D cursor to selection/aim mode.
 * @param type Cursor type.
 * @param size Size of cursor.
 */
void Map::setCursorType(CursorType type, int size)
{
	// reset cursor indicator cache
	_cacheWeapon = _cacheDamage = nullptr;
	_cacheIsCtrlPressed = false;
	_cacheCursorPosition = TileEngine::invalid;
	_cacheHasLOS = -1;

	_cursorType = type;
	if (_cursorType == CT_NORMAL)
		_cursorSize = size;
	else
		_cursorSize = 1;
}

/**
 * Gets the cursor type.
 * @return cursor type.
 */
CursorType Map::getCursorType() const
{
	return _cursorType;
}

void Map::addHitAnimation(Explosion *hit)
{
	_explosions.push_back(hit);
	// isHit() denotes a melee or psi animation. A shotgun's extra pellet
	// sprites go straight into the list so the camera follows the lead round.
	if (!hit->isHit()) _projectileCamera.landed(hit->getPosition());
}

// Use only observed flight and resolved hits. Looking ahead to the trajectory's
// endpoint would disclose unseen collisions and make misses move the camera early.
bool Map::updateProjectileCamera(const std::function<bool(const Position &)> &inView, bool zoom)
{
	auto &shot = _projectileCamera;
	const bool hit = shot.hitPending;
	shot.hitPending = false;
	if (shot.mode != ProjectileCamera::Smart || !_followProjectile || showsHiddenMovement()) return false;
	// The classic map hides small impact animations outside the squad's sight.
	if (hit && !_ownPictureHidden && !_explosionInFOV) return false;
	if (!hit && (!_projectile || _projectileLanded)) return false;
	const Position current = _camera->getMapOffset();
	// Most frames of rapid fire need no tile lookup or projection.
	if (shot.burst && shot.framed && !hit && current == shot.after) return false;

	const Position voxel = hit ? shot.impact : _projectile->getPosition();
	const Tile *tile = _save->getTile(voxel.toTile());
	if (!tile || voxel.x < 0 || voxel.y < 0 || voxel.z < 0) return false;
	if (!shot.player)
	{
		const Tile *target = _save->getTile(shot.target);
		if (!tile->getVisible() || !target || !target->getVisible()) return false;
	}

	const auto shownLevel = [this](const Position &pos)
	{
		const int level = _camera->getViewLevel();
		return _camera->getShowSingleLayer() ? pos.z == level : pos.z <= level || _camera->getShowAllLayers();
	};
	if (shot.pending)
	{
		// If flight was skipped, go straight to the hit. No detour to the aim tile.
		if (hit) shot.focus = voxel;
		const bool shown = shownLevel(shot.focus.toTile()) && (zoom || inView(shot.focus));
		if (shot.frame(shown, current))
		{
			_camera->centerOnPosition(shot.focus.toTile(), false);
			shot.after = _camera->getMapOffset();
			return hit;
		}
	}
	const bool level = shownLevel(voxel.toTile());
	// A zoom travelling to the target may still show the muzzle. Wait for
	// the target to enter the picture before treating that motion as a miss.
	const bool approaching = zoom && !hit && !shot.entered && !inView(shot.focus);
	if (!shot.follow(!approaching && level && inView(voxel), hit, current)) return false;
	shot.focus = voxel;
	// The optional 3DIso zoom owns its pan. The map still owns the floor.
	if (!zoom || !level) _camera->centerOnPosition(voxel.toTile(), false);
	shot.after = _camera->getMapOffset();
	return true;
}

void Map::finishProjectileCamera()
{
	if (_projectileCamera.shouldReturn(_camera->getMapOffset()))
	{
		_camera->setMapOffset(_projectileCamera.before);
		invalidate();
	}
	_projectileCamera = ProjectileCamera();
}

/**
 * Puts a projectile sprite on the map.
 * @param projectile Projectile to place.
 */
void Map::setProjectile(Projectile *projectile)
{
	_projectile = projectile;
	_projectileLanded = false;
	if (projectile && Options::battleSmoothCamera)
	{
		_launch = true;
	}
}

/**
 * Takes over the misses of a shot still flying when its last hit landed (first-person view,
 * setting "Each pellet on its own": the shot ends there, with its deaths and its next round, and
 * what still flies is leaving the map; a player's choice: they "fly on, nothing waits"). They
 * fly on to the map's edge only to be seen, on the map and in 3D (see moveStrays).
 * @param strays The projectiles, owned here from now on.
 */
void Map::addStrays(const std::vector<Projectile*> &strays)
{
	if (_strays.empty())
	{
		_straysMoved = SDL_GetTicks();
	}
	_strays.insert(_strays.end(), strays.begin(), strays.end());
}

/**
 * Moves the misses flying on after their shot (see addStrays) by the time passed since they last
 * moved, a step for each StrayStepTime as a shot moves (ProjectileFlyBState thinks at that pace),
 * whichever view shows (each calls this as it draws them); one at the end of its path, the map's
 * edge, goes.
 */
void Map::moveStrays()
{
	const Uint32 now = SDL_GetTicks();
	const Uint32 steps = (now - _straysMoved) / StrayStepTime;
	if (steps == 0)
	{
		return;
	}
	_straysMoved += steps * StrayStepTime;
	for (auto stray = _strays.begin(); stray != _strays.end(); )
	{
		bool flying = true;
		for (Uint32 step = 0; step < steps && flying; ++step)
		{
			flying = (*stray)->move(_strayVapor);
		}
		if (flying)
		{
			++stray;
			continue;
		}
		delete *stray;
		stray = _strays.erase(stray);
	}
}

/**
 * Notes a round landing (or a thrown item): where it ended and came from, its ammo's and
 * weapon's rules (the items may be gone by the time they're read) and which gun fired it (to
 * tell a soldier's two guns apart, never read), for the first-person views
 * (OpenXcom3D). They follow the projectile once a frame, so a round that starts and lands between
 * two of their frames (a light minigun's, a turbo laser's, with the battle's timer catching up
 * several steps a frame) went by unseen, leaving no hole (a player's report); they read these
 * instead, every frame. The last LandedShotsKept are kept.
 * @param projectile The round, just landed (still there).
 * @param partner The other gun's round of an akimbo volley, not the projectile.
 */
void Map::noteShotLanded(const Projectile *projectile, bool partner)
{
	if (!projectile)
	{
		return;
	}
	const BattleItem *ammo = projectile->getAmmo(), *weapon = projectile->getWeapon();
	_landedShots.push_back({ projectile, projectile->getPosition(0), projectile->getPosition(-100000), projectile->getItem() != nullptr, partner,
		ammo ? ammo->getRules() : nullptr, weapon ? weapon->getRules() : nullptr, weapon });
	if (_landedShots.size() > LandedShotsKept)
	{
		_landedShots.erase(_landedShots.begin());
	}
	++_landedShotsTotal;
}

/**
 * Gets the current projectile sprite on the map.
 * @return Projectile or 0 if there is no projectile sprite on the map.
 */
Projectile *Map::getProjectile() const
{
	return _projectile;
}

/**
 * Add new vapor particle.
 * @param pos Tile position of particle.
 * @param particle Particle to add.
 */
void Map::addVaporParticle(Position pos, Particle particle)
{
	if ((int)(_transparencies->size()) < (particle.getColor() + 1) * Mod::TransparenciesOpacityLevels * Mod::TransparenciesPaletteColors)
	{
		return;
	}
	if (pos.x >= _camera->getMapSizeX() || pos.y >= _camera->getMapSizeY())
	{
		return;
	}
	if (pos.x < 0 || pos.y < 0)
	{
		return;
	}

	auto& v = _vaporParticlesInit[_camera->getMapSizeX() * pos.y + pos.x];

	// as there will usually be more than one Particle, we prepare more space
	if (v.capacity() < 64)
	{
		v.reserve(64);
	}

	v.push_back(particle);
}

/**
 * Get all vapor for tile.
 * @param tile current tile.
 * @param topLayer if tile is top visible layer, if true then will return particles belongs to upper tiles.
 * @return range of particles that should be drawn.
 */
Collections::Range<const Particle*> Map::getVaporParticle(const Tile* tile, int topLayer) const
{
	Position pos = tile->getPosition();
	auto& v = _vaporParticles[_camera->getMapSizeX() * pos.y + pos.x];
	int startZ = pos.z * Particle::LayerAccuracy + (topLayer & 1);
	int endZ = startZ + Particle::LayerAccuracy / 2;
	auto* s = std::partition_point(v.data(), v.data() + v.size(), [&](const Particle& a){ return a.getLayerZ() < startZ; });
	auto* e = (topLayer & 2) ? v.data() + v.size() : std::partition_point(s, v.data() + v.size(), [&](const Particle& a){ return a.getLayerZ() < endZ; });
	return Collections::Range{ s, e };
}

/**
 * Gets a list of explosion sprites on the map.
 * @return A list of explosion sprites.
 */
std::list<Explosion*> *Map::getExplosions()
{
	return &_explosions;
}

/**
 * Gets the pointer to the camera.
 * @return Pointer to camera.
 */
Camera *Map::getCamera()
{
	return _camera;
}

/**
 * Timers only work on surfaces so we have to pass this on to the camera object.
 */
void Map::scrollMouse()
{
	_camera->scrollMouse();
}

/**
 * Timers only work on surfaces so we have to pass this on to the camera object.
 */
void Map::scrollKey()
{
	_camera->scrollKey();
}

/**
 * Modify the fade shade level if fade's in progress.
 */
void Map::fadeShade()
{
	bool hold = !_nightVisionHoldBlocked && SDL_GetKeyState(NULL)[Options::keyNightVisionHold];
	if ((_nightVisionOn && !hold) || (!_nightVisionOn && hold))
	{
		_nvColor = Options::oxceNightVisionColor;
		_save->setToggleNightVisionTemp(true);
		_save->setToggleNightVisionColorTemp(_nvColor);
		if (_fadeShade > NIGHT_VISION_SHADE) // 0 = max brightness
		{
			--_fadeShade;
		}
	}
	else
	{
		if (_nvColor != 0)
		{
			if (_fadeShade < _save->getGlobalShade())
			{
				// gradually fade away
				++_fadeShade;
			}
			else
			{
				// and at the end turn off night vision
				_nvColor = 0;
				_save->setToggleNightVisionTemp(false);
				_save->setToggleNightVisionColorTemp(0);
			}
		}
	}
}

/**
 * 3DIso (research): the shade drawTerrain draws a tile part in, given the one it has without OXCE's obstacles: a part that is
 * an obstacle to a shot takes the tile's (black unexplored, pulsing while they are shown) instead.
 * @param shade The part's shade otherwise (the tile's, or the wall's own: see getWallShade).
 */
int Map::obstacleShadeOf(Tile *tile, int part, int shade) const
{
	// (the floor pulses with any obstacle on its tile, the walls and the object only when they are one, as drawTerrain has it)
	if (part == O_FLOOR ? !tile->isObstacle() : !tile->getObstacle(part)) return shade;
	if (!tile->isDiscovered(O_FLOOR)) return 16;
	return _showObstacles && tile->isObstacle() ? getShadePulseForFrame(reShade(tile), _animFrame) : reShade(tile);
}

/**
 * Gets a list of waypoints on the map.
 * @return A list of waypoints.
 */
std::vector<Position> *Map::getWaypoints()
{
	return &_waypoints;
}

/**
 * Sets mouse-buttons' pressed state.
 * @param button Index of the button.
 * @param pressed The state of the button.
 */
void Map::setButtonsPressed(Uint8 button, bool pressed)
{
	setButtonPressed(button, pressed);
}

/**
 * Sets the unitDying flag.
 * @param flag True if the unit is dying.
 */
void Map::setUnitDying(bool flag)
{
	_unitDying = flag;
}

/**
 * Updates the selector to the last-known mouse position.
 */
void Map::refreshSelectorPosition()
{
	setSelectorPosition(_mouseX, _mouseY);
}

/**
 * Special handling for setting the height of the map viewport.
 * @param height the new base screen height.
 */
void Map::setHeight(int height)
{
	Surface::setHeight(height);
	_visibleMapHeight = height - _iconHeight;
	_message->setHeight((_visibleMapHeight < 200)? _visibleMapHeight : 200);
	_message->setY((_visibleMapHeight - _message->getHeight()) / 2);
}

/**
 * Special handling for setting the width of the map viewport.
 * @param width the new base screen width.
 */
void Map::setWidth(int width)
{
	int dX = width - getWidth();
	Surface::setWidth(width);
	_message->setX(_message->getX() + dX / 2);
}

/**
 * Get the hidden movement screen's vertical position.
 * @return the vertical position of the hidden movement window.
 */
int Map::getMessageY() const
{
	return _message->getY();
}

/**
 * Get the icon height.
 */
int Map::getIconHeight() const
{
	return _iconHeight;
}

/**
 * Get the icon width.
 */
int Map::getIconWidth() const
{
	return _iconWidth;
}

/**
 * Returns the angle(left/right balance) of a sound effect,
 * based off a map position.
 * @param pos the map position to calculate the sound angle from.
 * @return the angle of the sound (280 to 440).
 */
int Map::getSoundAngle(const Position& pos) const
{
	if (_soundListener)
	{
		return _soundListener(pos);
	}
	int midPoint = getWidth() / 2;
	Position relativePosition;

	_camera->convertMapToScreen(pos, &relativePosition);
	// cap the position to the screen edges relative to the center,
	// negative values indicating a left-shift, and positive values shifting to the right.
	relativePosition.x = Clamp((relativePosition.x + _camera->getMapOffset().x) - midPoint, -midPoint, midPoint);

	// convert the relative distance to a relative increment of an 80 degree angle
	// we use +- 80 instead of +- 90, so as not to go ALL the way left or right
	// which would effectively mute the sound out of one speaker.
	// since Mix_SetPosition uses modulo 360, we can't feed it a negative number, so add 360 instead.
	return 360 + (relativePosition.x / (midPoint / 80.0));
}

/**
 * Reset the camera smoothing bool.
 */
void Map::resetCameraSmoothing()
{
	_smoothingEngaged = false;
}

/**
 * Set the "explosion flash" bool.
 * @param flash should the screen be rendered in EGA this frame?
 */
void Map::setBlastFlash(bool flash)
{
	_flashScreen = flash;

	// Meridian: no frikin flashing!!
	_flashScreen = false;
}

/**
 * Checks if the screen is still being rendered in EGA.
 * @return if we are still in EGA mode.
 */
bool Map::getBlastFlash() const
{
	return _flashScreen;
}

/**
 * OpenXcom3D: the shade the first-person view lights a tile with, given its own (the game's): a tile with an obstacle to a
 * shot, while OXCE shows them, pulses as drawTerrain pulses all of its parts (a player, GitHub issue #300: "can't make shot
 * no longer flashes offending terrain in the way").
 * @param tile The tile.
 * @param shade Its shade otherwise.
 */
int Map::obstacleTileShade(Tile *tile, int shade) const
{
	return _showObstacles && tile->isObstacle() && tile->isDiscovered(O_FLOOR) ? getShadePulseForFrame(shade, _animFrame) : shade;
}

/**
 * Resets obstacle markers.
 */
void Map::resetObstacles(void)
{
	for (int z = 0; z < _save->getMapSizeZ(); z++)
		for (int y = 0; y < _save->getMapSizeY(); y++)
			for (int x = 0; x < _save->getMapSizeX(); x++)
			{
				Tile *tile = _save->getTile(Position(x, y, z));
				if (tile) tile->resetObstacle();
			}
	_showObstacles = false;
}

/**
 * Enables obstacle markers.
 */
void Map::enableObstacles(void)
{
	_showObstacles = true;
	if (_obstacleTimer)
	{
		_obstacleTimer->stop();
		_obstacleTimer->start();
	}
}

/**
 * Disables obstacle markers.
 */
void Map::disableObstacles(void)
{
	_showObstacles = false;
	if (_obstacleTimer)
	{
		_obstacleTimer->stop();
	}
}

}
