#pragma once

// Presentation-only visual polish for all 6 fighters, status effects, shadows,
// stage-coherent rim lighting, floor reflections, afterimages, and combat sparks.
// Never modifies RDA::CombatWorld simulation state.

#include "CanonicalPresentation.h"
#include "RDACombatWorld.h"
#include "raylib.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace RDACharacterFX {

struct StageLight {
    Color keyRim;
    Color fillRim;
    Color ambientShadow;
    float reflectionAlpha;
    float keyDirX;
};

inline Color HexColor(uint32_t rgb, float alpha = 1.0f) {
    return Color{
        static_cast<unsigned char>((rgb >> 16) & 0xFF),
        static_cast<unsigned char>((rgb >> 8) & 0xFF),
        static_cast<unsigned char>(rgb & 0xFF),
        static_cast<unsigned char>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f)
    };
}

inline StageLight GetStageLight(RDA::StageId stage) {
    switch (stage) {
    case RDA::StageId::CaisDaCidade:
        return {HexColor(0x7de2ff, 1.0f), HexColor(0x356fb8, 1.0f), HexColor(0x1f6b99, 1.0f), 0.14f, 1.0f};
    case RDA::StageId::CozinhaMacabra:
        return {HexColor(0xffbe73, 1.0f), HexColor(0x63e696, 1.0f), HexColor(0x693418, 1.0f), 0.08f, -1.0f};
    case RDA::StageId::Sitio:
    default:
        return {HexColor(0xfff0c4, 1.0f), HexColor(0x8ec468, 1.0f), HexColor(0x4d3418, 1.0f), 0.0f, 1.0f};
    }
}

struct FighterStatusTimers {
    int passiveFrames = 0;
    int offensiveDebuffFrames = 0;
    int damageReductionFrames = 0;
    int armorHits = 0;
    int parryFrames = 0;
    int freezeFrames = 0;
    int hitStopFrames = 0;
};

struct AfterimageSample {
    bool valid = false;
    Texture2D texture{};
    int frameSize = 256;
    int frame = 0;
    int facing = 1;
    int sole = 6;
    float x = 0.0f;
    float y = 0.0f;
    float rotation = 0.0f;
    float scale = 1.0f;
    Color tint{255, 255, 255, 0};
};

struct HitSpark {
    bool active = false;
    float x = 0.0f;
    float y = 0.0f;
    float age = 0.0f;
    float duration = 0.19f;
    bool blocked = false;
    bool heavy = false;
    bool parry = false;
    Color accent{255, 213, 92, 255};
};

struct DustPuff {
    bool active = false;
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float age = 0.0f;
    float duration = 0.28f;
    float radius = 5.0f;
};

class CombatFXSystem {
public:
    float flashAlpha = 0.0f;
    Color flashColor{201, 238, 255, 255};

    void Reset() {
        lastWorldFrame = -1;
        for (auto& trail : trails) trail = {};
        sparks = {};
        dusts = {};
        prevHealth = {-1, -1};
        prevCombo = {0, 0};
        prevGrounded = {true, true};
        prevState = {RDA::FighterState::Idle, RDA::FighterState::Idle};
        flashAlpha = 0.0f;
    }

    void Update(float dt, const RDA::WorldSnapshot& snap, bool particlesEnabled, bool trailsEnabled, bool postFxEnabled, int quality) {
        if (!std::isfinite(dt) || dt <= 0.0f) return;
        const float step = std::min(dt, 0.05f);
        if (snap.frame < lastWorldFrame) Reset();

        if (snap.paused) return;

        flashAlpha = std::max(0.0f, flashAlpha - step * 3.8f);
        for (auto& sp : sparks) {
            if (!sp.active) continue;
            sp.age += step;
            if (sp.age >= sp.duration) sp.active = false;
        }
        for (auto& d : dusts) {
            if (!d.active) continue;
            d.age += step;
            d.x += d.vx * step * 60.0f;
            d.y += d.vy * step * 60.0f;
            d.vx *= 0.90f;
            if (d.age >= d.duration) d.active = false;
        }

        if (snap.frame == lastWorldFrame) return;
        lastWorldFrame = snap.frame;

        for (int i = 0; i < 2; ++i) {
            const auto& f = snap.fighters[static_cast<size_t>(i)];
            const auto& opp = snap.fighters[static_cast<size_t>(1 - i)];
            const auto& oppDef = RDA::GetFighterDef(opp.id);

            if (prevHealth[i] >= 0) {
                const bool tookDamage = f.health < prevHealth[i];
                const bool enteredHit = (f.state == RDA::FighterState::HitStun || f.state == RDA::FighterState::Knockdown ||
                                         f.state == RDA::FighterState::Knockout) &&
                                        (prevState[i] != f.state || tookDamage || opp.comboCount > prevCombo[1 - i]);
                const bool enteredBlock = (f.state == RDA::FighterState::BlockStanding || f.state == RDA::FighterState::BlockCrouching) &&
                                          (tookDamage || (opp.moveConnected && prevState[i] != f.state));

                if ((enteredHit || enteredBlock) && (quality >= 1 || trailsEnabled)) {
                    const bool heavy = (prevHealth[i] - f.health) >= 75 ||
                                       f.state == RDA::FighterState::Knockdown ||
                                       f.state == RDA::FighterState::Knockout ||
                                       opp.state == RDA::FighterState::SpecialAttack;
                    Vector2 contact{f.x - f.facing * 12.0f, f.y - 58.0f};
                    if (!opp.hitboxesWorld.empty() && !f.hurtboxesWorld.empty()) {
                        const auto& hb = opp.hitboxesWorld.front();
                        const auto& hurt = f.hurtboxesWorld.front();
                        contact.x = 0.5f * ((hb.x + hb.width * 0.5f) + (hurt.x + hurt.width * 0.5f));
                        contact.y = 0.5f * ((hb.y + hb.height * 0.5f) + (hurt.y + hurt.height * 0.5f));
                    }
                    SpawnSpark(contact.x, contact.y, enteredBlock && !enteredHit, heavy, f.parryFrames > 0,
                               HexColor(oppDef.accentColor, 1.0f));
                    if (postFxEnabled && quality >= 3 && heavy && !enteredBlock) {
                        flashAlpha = f.state == RDA::FighterState::Knockout ? 0.24f : 0.12f;
                        flashColor = HexColor(oppDef.accentColor, 1.0f);
                    }
                }

                // Foot dust on takeoff, landing, or knockdown
                if (particlesEnabled && quality >= 2) {
                    if (prevGrounded[i] && !f.grounded) {
                        SpawnDustBurst(f.x, static_cast<float>(RDA::kGroundY) + 1.0f, 3);
                    } else if (!prevGrounded[i] && f.grounded) {
                        SpawnDustBurst(f.x, static_cast<float>(RDA::kGroundY) + 1.0f, 4);
                    } else if (f.state == RDA::FighterState::Knockdown && prevState[i] != RDA::FighterState::Knockdown) {
                        SpawnDustBurst(f.x, static_cast<float>(RDA::kGroundY) + 1.0f, 6);
                    }
                }
            }
            prevHealth[i] = f.health;
            prevCombo[i] = f.comboCount;
            prevGrounded[i] = f.grounded;
            prevState[i] = f.state;
        }
    }

    void RecordAfterimage(int fighterIdx, int worldFrame, const RDA::FighterDef& def, const RDA::FighterSnapshot& snap,
                          Texture2D tex, int frameSize, int frame, int sole, float drawX, float drawY,
                          bool enabled, int quality) {
        auto& buf = trails[static_cast<size_t>(fighterIdx)];
        if (!enabled || quality < 3 || !snap.visible || tex.id == 0) {
            if (!enabled || quality < 3) buf = {};
            return;
        }
        const bool isSpecialOrSuper = snap.state == RDA::FighterState::SpecialAttack ||
                                      (snap.poseMoveId && (std::strncmp(snap.poseMoveId, "special", 7) == 0 ||
                                                           std::strcmp(snap.poseMoveId, def.special1.id) == 0 ||
                                                           std::strcmp(snap.poseMoveId, def.special2.id) == 0 ||
                                                           std::strcmp(snap.poseMoveId, def.superMove.id) == 0));
        const bool isFastLunge = std::fabs(snap.velocityX) > 4.2f;
        const int interval = quality >= 4 ? 2 : 3;
        if (worldFrame == buf.lastRecordedFrame) return;
        buf.lastRecordedFrame = worldFrame;

        if ((isSpecialOrSuper || isFastLunge) && (worldFrame % interval == 0)) {
            buf.samples[static_cast<size_t>(buf.head)] = AfterimageSample{
                true, tex, frameSize, frame, snap.facing, sole, drawX, drawY,
                snap.victimRotation, snap.victimScale,
                HexColor(isSpecialOrSuper ? def.accentColor : def.bodyColor, 1.0f)
            };
            buf.head = (buf.head + 1) % 4;
        } else if (!isSpecialOrSuper && !isFastLunge && (worldFrame % 3 == 0)) {
            // Decay oldest ghost smoothly once move ends
            buf.samples[static_cast<size_t>(buf.head)].valid = false;
            buf.head = (buf.head + 1) % 4;
        }
    }

    void DrawAfterimages(int fighterIdx, int quality, bool enabled) const {
        if (!enabled || quality < 3) return;
        const auto& buf = trails[static_cast<size_t>(fighterIdx)];
        const int maxGhosts = quality >= 4 ? 4 : 2;
        for (int g = 0; g < maxGhosts; ++g) {
            const int idx = (buf.head - 1 - g + 4) % 4;
            const auto& s = buf.samples[static_cast<size_t>(idx)];
            if (!s.valid || s.texture.id == 0) continue;
            const float alpha = (quality >= 4 ? 0.34f : 0.24f) * (1.0f - static_cast<float>(g) / static_cast<float>(maxGhosts + 0.4f));
            DrawTintedFrame(s.texture, s.frameSize, s.frame, s.x, s.y, s.facing, s.sole, s.rotation, s.scale,
                            ColorAlpha(s.tint, alpha));
        }
    }

    static void DrawTintedFrame(Texture2D texture, int frameSize, int frame, float worldX, float worldY,
                                int facing, int solePad, float rotationRad, float scale, Color tint) {
        if (texture.id == 0) return;
        const float size = static_cast<float>(frameSize);
        Rectangle src{static_cast<float>(frame * frameSize), 0.0f, facing >= 0 ? size : -size, size};
        const float destSize = size * scale;
        Rectangle dest{std::round(worldX), std::round(worldY + static_cast<float>(solePad) * scale), destSize, destSize};
        DrawTexturePro(texture, src, dest, Vector2{destSize * 0.5f, destSize}, rotationRad * (180.0f / 3.14159265f), tint);
    }

    static void DrawFighterShadow(const RDA::FighterDef& def, const RDA::FighterSnapshot& snap,
                                  RDA::StageId stage, int quality, bool lighting) {
        if (!snap.visible || snap.cutBelowY >= 0) return;
        const float baseWidth = std::max(72.0f, std::round(def.stats.pushbox.width * 2.25f));
        const float elevation = std::max(0.0f, static_cast<float>(RDA::kGroundY) - snap.y);
        const float airRatio = std::min(1.0f, elevation / 120.0f);
        const float scaleX = 1.0f - airRatio * 0.42f;
        const float scaleY = 1.0f - airRatio * 0.28f;
        const float alpha = 0.55f - airRatio * 0.25f;
        const int cx = static_cast<int>(std::round(snap.x));
        const int cy = RDA::kGroundY + 2;

        if (quality == 0) {
            DrawEllipse(cx, cy, baseWidth * 0.36f * scaleX, 5.5f * scaleY, Color{4, 6, 14, static_cast<unsigned char>(alpha * 220)});
            return;
        }
        if (quality >= 2 && lighting) {
            const StageLight sl = GetStageLight(stage);
            DrawEllipse(cx, cy, (baseWidth + 10.0f) * 0.5f * scaleX, 8.0f * scaleY, ColorAlpha(sl.ambientShadow, alpha * 0.55f));
        }
        DrawEllipse(cx, cy, baseWidth * 0.5f * scaleX, 6.5f * scaleY, Color{3, 5, 10, static_cast<unsigned char>(alpha * 255)});
        DrawEllipse(cx, cy, baseWidth * 0.35f * scaleX, 3.8f * scaleY, Color{1, 2, 6, static_cast<unsigned char>(alpha * 235)});
    }

    static void DrawFighterReflection(Texture2D texture, int frameSize, int frame,
                                      const RDA::FighterSnapshot& snap, float drawX, float drawY,
                                      int solePad, RDA::StageId stage, int quality, bool lighting, int renderScale) {
        if (quality < 4 || !lighting || !snap.visible || snap.cutBelowY >= 0 || texture.id == 0) return;
        const StageLight sl = GetStageLight(stage);
        if (sl.reflectionAlpha <= 0.01f) return;
        const float elevation = std::max(0.0f, static_cast<float>(RDA::kGroundY) - snap.y);
        if (elevation > 90.0f) return;
        const float fade = sl.reflectionAlpha * (1.0f - elevation / 90.0f);
        const float size = static_cast<float>(frameSize);
        const float destW = size * snap.victimScale;
        const float destH = size * snap.victimScale * 0.34f;
        Rectangle src{static_cast<float>(frame * frameSize), 0.0f, snap.facing >= 0 ? size : -size, -size};
        const float groundFloorY = static_cast<float>(RDA::kGroundY) + 3.0f + elevation * 0.32f;
        Rectangle dest{std::round(drawX) - destW * 0.5f, std::round(groundFloorY - static_cast<float>(solePad) * 0.34f), destW, destH};
        const int sc = std::max(1, renderScale);
        BeginScissorMode(0, (RDA::kGroundY + 2) * sc, RDA::kLogicalWidth * sc, (RDA::kLogicalHeight - (RDA::kGroundY + 2)) * sc);
        DrawTexturePro(texture, src, dest, Vector2{0.0f, 0.0f}, 0.0f, ColorAlpha(sl.keyRim, fade));
        EndScissorMode();
    }

    static void DrawFighterRimAndAura(Texture2D texture, int frameSize, int frame,
                                      const RDA::FighterDef& def, const RDA::FighterSnapshot& snap,
                                      float drawX, float drawY, int solePad,
                                      RDA::StageId stage, int quality, bool lighting, int worldFrame) {
        if (!lighting || quality < 2 || !snap.visible || texture.id == 0) return;
        const StageLight sl = GetStageLight(stage);
        const float keyAlpha = (def.id == RDA::FighterId::GutoBarba ? 0.34f : 0.22f) * (quality >= 3 ? 1.15f : 0.90f);
        const float fillAlpha = quality >= 4 ? 0.20f : 0.14f;

        if (quality >= 4) {
            // Soft outer atmospheric key-light halo
            DrawTintedFrame(texture, frameSize, frame, drawX + sl.keyDirX * 2.0f, drawY - 1.0f, snap.facing, solePad,
                            snap.victimRotation, snap.victimScale, ColorAlpha(sl.keyRim, 0.11f));
        }
        // Crisp 1px directional key rim
        DrawTintedFrame(texture, frameSize, frame, drawX + sl.keyDirX, drawY, snap.facing, solePad,
                        snap.victimRotation, snap.victimScale, ColorAlpha(sl.keyRim, std::min(0.45f, keyAlpha)));
        if (quality >= 3) {
            // Subtle opposite fill rim
            DrawTintedFrame(texture, frameSize, frame, drawX - sl.keyDirX, drawY, snap.facing, solePad,
                            snap.victimRotation, snap.victimScale, ColorAlpha(sl.fillRim, fillAlpha));
        }
        // Super-ready energy aura on High / Ultra High
        if (quality >= 3 && snap.meter >= 50 && snap.health > 0) {
            const float pulse = 0.5f + 0.5f * std::sin(worldFrame * 0.14f);
            const Color accent = HexColor(def.accentColor, 1.0f);
            const int cx = static_cast<int>(std::round(snap.x));
            const int cy = static_cast<int>(std::round(snap.y));
            DrawEllipseLines(cx, cy - 2, 26.0f + pulse * 4.0f, 5.5f + pulse * 1.5f, ColorAlpha(accent, 0.35f + pulse * 0.35f));
            if (quality >= 4) {
                DrawEllipse(cx, cy - 36, 20.0f + pulse * 5.0f, 38.0f + pulse * 5.0f, ColorAlpha(accent, 0.055f + pulse * 0.045f));
                for (int p = 0; p < 5; ++p) {
                    const float prog = std::fmod(worldFrame * 0.025f + p * 0.2f, 1.0f);
                    const float px = snap.x + std::sin(worldFrame * 0.08f + p * 1.7f) * 18.0f;
                    const float py = snap.y - 4.0f - prog * 68.0f;
                    DrawRectangle(static_cast<int>(px), static_cast<int>(py), 2, 3, ColorAlpha(accent, (1.0f - prog) * 0.65f));
                }
            }
        }
    }

    static void DrawFighterStatusIndicators(const RDA::FighterSnapshot& snap, const FighterStatusTimers& timers,
                                            int quality, int worldFrame) {
        if (quality < 1 || !snap.visible) return;
        const int cx = static_cast<int>(std::round(snap.x));
        const int cy = static_cast<int>(std::round(snap.y));
        auto pulse = [&](int phase, int period) {
            const int m = phase % period;
            return std::fabs(static_cast<float>(m) - period * 0.5f) / (period * 0.5f);
        };
        if (timers.passiveFrames > 0) {
            const float a = 0.45f + pulse(timers.passiveFrames, 30) * 0.40f;
            DrawEllipse(cx, cy - 3, 29.0f, 5.5f, ColorAlpha(HexColor(0x29d9ff), a * 0.22f));
            DrawEllipseLines(cx, cy - 3, 29.0f, 5.5f, ColorAlpha(HexColor(0x29d9ff), a));
        }
        if (timers.armorHits > 0) {
            const float a = 0.52f + pulse(snap.stateFrame, 24) * 0.28f;
            DrawEllipse(cx, cy - 43, 26.0f, 42.0f, ColorAlpha(HexColor(0xcde2f2), a * 0.10f));
            DrawEllipseLines(cx, cy - 43, 26.0f, 42.0f, ColorAlpha(HexColor(0xe6f2ff), a));
        }
        if (timers.parryFrames > 0) {
            const float a = 0.65f + 0.35f * std::sin(worldFrame * 0.5f);
            DrawCircleLines(cx, cy - 46, 30.0f, ColorAlpha(HexColor(0xffd55c), a));
        }
        if (timers.freezeFrames > 0) {
            static constexpr float shards[6][3] = {
                {-26, -66, 9}, {25, -54, 11}, {-22, -32, 8}, {24, -76, 9}, {-30, -14, 7}, {28, -22, 8}
            };
            for (int i = 0; i < 6; ++i) {
                const float a = 0.48f + pulse(timers.freezeFrames + i * 5, 20) * 0.42f;
                const float sx = snap.x + shards[i][0] * snap.facing;
                const float sy = snap.y + shards[i][1];
                DrawRectanglePro(Rectangle{sx, sy, 3.0f, shards[i][2]}, Vector2{1.5f, shards[i][2] * 0.5f},
                                 (i % 2 ? 28.0f : -28.0f), ColorAlpha(HexColor(0x96f0ff), a));
            }
        }
    }

    static void DrawProjectileGlow(const RDA::ProjectileSnapshot& proj, Color accent, int quality, bool lighting) {
        if (!lighting || quality < 3) return;
        const float r = proj.active ? (quality >= 4 ? 24.0f : 18.0f) : 11.0f;
        DrawCircleGradient(static_cast<int>(proj.x), static_cast<int>(proj.y), r, ColorAlpha(accent, 0.24f), ColorAlpha(accent, 0.0f));
        DrawCircleGradient(static_cast<int>(proj.x - proj.facing * 9.0f), static_cast<int>(proj.y), r * 0.7f, ColorAlpha(accent, 0.14f), ColorAlpha(accent, 0.0f));
        if (quality >= 4) {
            DrawCircleGradient(static_cast<int>(proj.x - proj.facing * 18.0f), static_cast<int>(proj.y), r * 0.48f, ColorAlpha(accent, 0.09f), ColorAlpha(accent, 0.0f));
        }
    }

    void DrawCombatSparksAndDust(int quality, bool particlesEnabled, bool trailsEnabled, bool postFxEnabled) const {
        if (particlesEnabled && quality >= 2) {
            for (const auto& d : dusts) {
                if (!d.active) continue;
                const float p = d.age / d.duration;
                const float alpha = (1.0f - p) * 0.42f;
                DrawEllipse(static_cast<int>(d.x), static_cast<int>(d.y), d.radius * (0.7f + p * 0.9f),
                            d.radius * 0.48f * (0.7f + p * 0.6f), ColorAlpha(HexColor(0xd9d2c4), alpha));
            }
        }
        if (quality >= 1 || trailsEnabled) {
            for (const auto& sp : sparks) {
                if (!sp.active) continue;
                const float p = sp.age / sp.duration;
                const float inv = 1.0f - p;
                const float radius = (sp.heavy ? 20.0f : 12.0f) * (0.45f + p);
                if (sp.blocked || sp.parry) {
                    const Color col = sp.parry ? HexColor(0xffd55c, inv) : HexColor(0x80e7ff, inv);
                    DrawCircleLines(static_cast<int>(sp.x), static_cast<int>(sp.y), radius * 0.78f, col);
                    if (quality >= 3) {
                        DrawCircleLines(static_cast<int>(sp.x), static_cast<int>(sp.y), radius * 0.48f, ColorAlpha(WHITE, inv * 0.75f));
                    }
                } else {
                    const int rays = (sp.heavy && quality >= 3) ? 10 : 6;
                    const Color rayCol = sp.heavy ? ColorAlpha(sp.accent, inv) : HexColor(0xffd269, inv);
                    for (int r = 0; r < rays; ++r) {
                        const float ang = r * (6.2831853f / static_cast<float>(rays)) + (sp.heavy ? 0.25f : 0.0f);
                        const float dx = std::cos(ang), dy = std::sin(ang);
                        DrawLineEx(Vector2{sp.x + dx * radius * 0.28f, sp.y + dy * radius * 0.28f},
                                   Vector2{sp.x + dx * radius, sp.y + dy * radius},
                                   (sp.heavy && quality >= 3) ? 1.8f : 1.1f, rayCol);
                    }
                    if (sp.heavy && quality >= 3) {
                        DrawCircleLines(static_cast<int>(sp.x), static_cast<int>(sp.y), radius * 0.9f, ColorAlpha(WHITE, inv * 0.55f));
                    }
                }
                DrawRectangle(static_cast<int>(sp.x - 2), static_cast<int>(sp.y - 2), 4, 4, ColorAlpha(HexColor(0xf5f9e5), inv * 0.9f));
            }
        }
        if (postFxEnabled && quality >= 3 && flashAlpha > 0.005f) {
            DrawRectangle(0, 54, RDA::kLogicalWidth, RDA::kLogicalHeight - 54, ColorAlpha(flashColor, flashAlpha));
        }
    }

private:
    struct TrailBuffer {
        std::array<AfterimageSample, 4> samples{};
        int head = 0;
        int lastRecordedFrame = -1;
    };

    int lastWorldFrame = -1;
    std::array<TrailBuffer, 2> trails{};
    std::array<HitSpark, 8> sparks{};
    std::array<DustPuff, 16> dusts{};
    int sparkCursor = 0;
    int dustCursor = 0;
    std::array<int, 2> prevHealth{-1, -1};
    std::array<int, 2> prevCombo{0, 0};
    std::array<bool, 2> prevGrounded{true, true};
    std::array<RDA::FighterState, 2> prevState{RDA::FighterState::Idle, RDA::FighterState::Idle};

    void SpawnSpark(float x, float y, bool blocked, bool heavy, bool parry, Color accent) {
        sparks[static_cast<size_t>(sparkCursor)] = HitSpark{
            true, x, y, 0.0f, heavy ? 0.22f : 0.16f, blocked, heavy, parry, accent
        };
        sparkCursor = (sparkCursor + 1) % static_cast<int>(sparks.size());
    }

    void SpawnDustBurst(float x, float y, int count) {
        for (int i = 0; i < count; ++i) {
            const float spread = (static_cast<float>(i) - (count - 1) * 0.5f) * 0.65f;
            dusts[static_cast<size_t>(dustCursor)] = DustPuff{
                true, x + spread * 4.0f, y, spread * 1.1f, -0.35f - (i % 2) * 0.2f, 0.0f, 0.26f, 4.5f + (i % 2) * 1.5f
            };
            dustCursor = (dustCursor + 1) % static_cast<int>(dusts.size());
        }
    }
};

} // namespace RDACharacterFX
