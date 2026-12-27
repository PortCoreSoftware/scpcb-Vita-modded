#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "decals.h"
#include "game.h"
#include "items.h"
#include "npcs.h"
#include "scp294.h"

Game G;

static Sound *g_step[2][2][8];
static Sound *g_step_pd[3], *g_step_forest[3];
static Sound *g_breath[2][4];

void player_msg(const char *text, float secs)
{
    str_copy(G.pl.msg, text, sizeof(G.pl.msg));
    G.pl.msg_timer = secs * 70.0f;
}

static int g_dead, g_death_anim;
static vec3 g_head;
static float g_head_pitch, g_head_speed, g_death_pitch, g_death_yaw, g_head_yaw, g_death_roll;
static float g_look_x, g_look_y;

void player_camera(vec3 *eye, float *pitch, float *yaw, float *roll);

static float ease(float target, float current, float smooth)
{
    return current + (target - current) * minf(G.fps_factor / smooth, 1.0f);
}

static int in_pocket_deep(void)
{
    float y;
    if (!G.w || G.pl.room < 0 || strcmp(world_room_name(G.w, G.pl.room), "pocketdimension")) return 0;
    y = G.pl.pos.y - G.w->rooms[G.pl.room].off.y;
    return y < 2000.0f * RS || y > 2608.0f * RS;
}

static void death_camera(float f)
{
    CollResult cr;
    vec3 fwd;
    float side;
    if (!g_dead) {
        float pitch, yaw, roll;
        player_camera(&g_head, &pitch, &yaw, &roll);
        g_death_anim = Rand(0, 1);
        g_head_pitch = 0;
        g_head_speed = 0;
        g_death_pitch = pitch;
        g_death_yaw = yaw;
        g_head_yaw = yaw;
        g_death_roll = 0;
        g_dead = 1;
    }
    if (!G.in_menu) {
        g_death_yaw = wrap_angle(g_death_yaw - G.in.rx * 2.0f * f);
        g_death_pitch = clampf(g_death_pitch + G.in.ry * (G.set.invert_y ? -1.5f : 1.5f) * f, -85.0f, 85.0f);
    }
    if (!G.w) return;
    side = g_death_anim ? 1.0f : -1.0f;
    fwd = m4_dir(m4_entity(v3(0, 0, 0), g_head_pitch, g_head_yaw, 0, 1, 1, 1), v3(0, 0, 1));
    g_head = world_move(G.w, g_head, 0.15f, 0.15f, v3scale(fwd, -side * g_head_speed * f), &cr);
    if (cr.ground || (cr.hit && cr.low_y < g_head.y - 0.01f)) {
        g_head_speed = 0;
    } else {
        g_head_pitch = ease(90.0f * side, g_head_pitch, 20.0f);
        g_death_pitch = clampf(ease(g_head_pitch + 40.0f * side, g_death_pitch, 40.0f), -85.0f, 85.0f);
        g_death_yaw = wrap_angle(g_death_yaw + side * 0.4f * f);
        g_head_speed -= 0.002f * f;
    }
}

static void push_from_npcs(void)
{
    Player *p = &G.pl;
    CollResult cr;
    int i;
    if (!G.w) return;
    for (i = 0; i < g_nnpcs; i++) {
        const Npc *n = &g_npcs[i];
        float dx, dz, d, gap;
        if (!n->alive || n->hidden || n->is_dead || n->r <= 0) continue;
        if (n->type == NPC_TENTACLE || n->type == NPC_1048A || n->type == NPC_5131 || n->type == NPC_372) continue;
        if (fabsf(n->pos.y - p->pos.y) > 0.6f) continue;
        dx = p->pos.x - n->pos.x;
        dz = p->pos.z - n->pos.z;
        d = sqrtf(dx * dx + dz * dz);
        gap = 0.15f + n->r - d;
        if (gap <= 0 || d < 0.001f) continue;
        p->pos = world_move(G.w, p->pos, 0.15f, 0.30f, v3(dx / d * gap, 0, dz / d * gap), &cr);
    }
}

void player_init(vec3 pos, float yaw)
{
    Player *p = &G.pl;
    int i, k;
    float keep_gm = (float)p->godmode;
    memset(p, 0, sizeof(*p));
    p->godmode = (int)keep_gm;
    g_dead = 0;
    p->pos = pos;
    p->yaw = yaw;
    p->stamina = 100.0f;
    p->stamina_effect = 1.0f;
    p->blink_freq = 70.0f * 6.0f * 3.0f / 3.0f;
    p->blink_timer = p->blink_freq;
    p->blink_effect = 1.0f;
    p->playable = 1;
    p->room = -1;
    p->prev_room = -1;
    if (!g_step[0][0][0]) {
        for (i = 0; i < 8; i++) {
            char rel[64];
            snprintf(rel, sizeof(rel), "Step/Step%d", i + 1);
            g_step[0][0][i] = snd_get(rel);
            snprintf(rel, sizeof(rel), "Step/Run%d", i + 1);
            g_step[0][1][i] = snd_get(rel);
            snprintf(rel, sizeof(rel), "Step/StepMetal%d", i + 1);
            g_step[1][0][i] = snd_get(rel);
            snprintf(rel, sizeof(rel), "Step/RunMetal%d", i + 1);
            g_step[1][1][i] = snd_get(rel);
            for (k = 0; k < 2; k++) { snd_pin(g_step[0][k][i]); snd_pin(g_step[1][k][i]); }
        }
        for (i = 0; i < 3; i++) {
            char rel[64];
            snprintf(rel, sizeof(rel), "Step/StepPD%d", i + 1);
            g_step_pd[i] = snd_get(rel);
            snprintf(rel, sizeof(rel), "Step/StepForest%d", i + 1);
            g_step_forest[i] = snd_get(rel);
            snd_pin(g_step_pd[i]);
            snd_pin(g_step_forest[i]);
        }
        for (i = 0; i < 4; i++) {
            char rel[64];
            snprintf(rel, sizeof(rel), "Character/D9341/breath%d", i);
            g_breath[0][i] = snd_get(rel);
            snprintf(rel, sizeof(rel), "Character/D9341/breath%dgas", i);
            g_breath[1][i] = snd_get(rel);
            if (!g_breath[1][i]) g_breath[1][i] = g_breath[0][i];
            snd_pin(g_breath[0][i]);
            snd_pin(g_breath[1][i]);
        }
    }
}

void player_teleport(vec3 pos)
{
    G.pl.pos = pos;
    G.pl.drop_speed = 0;
}

float player_eye_height(void) { return 0.6f - G.pl.crouch_state * 0.3f; }

int player_blinking(void) { return G.pl.blink_timer < -2.0f && G.pl.blink_timer > -16.0f; }

void player_kill(const char *msg)
{
    Player *p = &G.pl;
    if (p->godmode || p->kill_timer < 0) return;
    if (msg && msg[0]) str_copy(p->death_msg, msg, sizeof(p->death_msg));
    p->kill_timer = minf(-1.0f, p->kill_timer);
    p->dead = 1;
    snd_play(snd_get("Character/D9341/Damage1"), 1.0f, 0, 0);
    plat_log("player died: %s", p->death_msg);
}

static int using427(void)
{
    int k;
    for (k = 0; k < MAX_INV; k++)
        if (g_inv[k] >= 0 && !strcmp(g_itpl[g_items[g_inv[k]].tmpl].temp, "scp427") && g_items[g_inv[k]].state2 > 0) return 1;
    return 0;
}

static int g_cough_ch, g_427_ch[2];

static void cough(void)
{
    char rel[40];
    if (ch_playing(g_cough_ch)) return;
    snprintf(rel, sizeof(rel), "Character/D9341/Cough%d", Rand(1, 3));
    g_cough_ch = snd_play(snd_get(rel), 1.0f, 0, 0);
}

static void afflictions(Player *p, float f)
{
    int i, use = using427();
    float prev = G.i427_timer;
    if (G.i427_timer < 70.0f * 360.0f) {
        if (use) {
            G.i427_timer += f;
            p->injuries = maxf(p->injuries - 0.0005f * f, 0.0f);
            if (p->bloodloss > 0 && p->injuries <= 1.0f) p->bloodloss = maxf(p->bloodloss - 0.001f * f, 0.0f);
            p->infect = maxf(p->infect - 0.001f * f, 0.0f);
            for (i = 0; i < 6; i++) G.scp1025[i] = maxf(G.scp1025[i] - 0.001f * f, 0.0f);
            if (!ch_playing(g_427_ch[0])) g_427_ch[0] = snd_play(snd_get("SCP/427/Effect"), 1.0f, 0, 0);
            if (G.i427_timer >= 70.0f * 180.0f && !ch_playing(g_427_ch[1])) g_427_ch[1] = snd_play(snd_get("SCP/427/Transform"), 1.0f, 0, 0);
            if (prev < 70.0f * 60.0f && G.i427_timer >= 70.0f * 60.0f) player_msg("You feel refreshed and energetic.", 5);
            else if (prev < 70.0f * 180.0f && G.i427_timer >= 70.0f * 180.0f) player_msg("You feel gentle muscle spasms all over your body.", 5);
        } else {
            for (i = 0; i < 2; i++)
                if (ch_playing(g_427_ch[i])) ch_stop(g_427_ch[i]);
        }
    } else {

        if (prev - f < 70.0f * 360.0f)
            player_msg("Your muscles are swelling. You feel more powerful than ever.", 5);
        else if (prev - f < 70.0f * 390.0f && prev >= 70.0f * 390.0f)
            player_msg("You can't feel your legs. But you don't need legs anymore.", 5);
        G.i427_timer += f;
        if (!ch_playing(g_427_ch[0])) g_427_ch[0] = snd_play(snd_get("SCP/427/Effect"), 1.0f, 0, 0);
        if (!ch_playing(g_427_ch[1])) g_427_ch[1] = snd_play(snd_get("SCP/427/Transform"), 1.0f, 0, 0);
        if (Rnd(0, 200) < 2.0f) {
            char rel[40];
            int ch;
            decal_floor(20, v3(p->pos.x + Rnd(-0.05f, 0.05f), p->pos.y - 0.05f, p->pos.z + Rnd(-0.05f, 0.05f)), 1.0f, Rnd(0.03f, 0.08f) * 2.0f);
            snprintf(rel, sizeof(rel), "Character/D9341/BloodDrip%d", Rand(0, 2));
            ch = snd_play(snd_get(rel), Rnd(0.0f, 0.8f), 0, 0);
            ch_set_pitch(ch, Rnd(20000.0f, 30000.0f) / 44100.0f);
            p->blur_timer = 800.0f;
        }
        if (G.i427_timer >= 70.0f * 420.0f)
            player_kill("\"Requesting support from MTF Nu-7. We need more firepower to take this thing down.\"");
        else if (G.i427_timer >= 70.0f * 390.0f)
            p->crouch = 1;
    }

    for (i = 0; i < 6; i++) {
        float s = G.scp1025[i];
        int grows = !use && G.i427_timer < 70.0f * 360.0f;
        if (s <= 0) continue;
        switch (i) {
        case 0:
            if (f > 0 && Rand(1, 1000) == 1) cough();
            p->stamina -= f * 0.3f;
            break;
        case 1:
            if (Rand(1, 9000) == 1 && p->msg_timer <= 0) player_msg("Your skin is feeling itchy.", 4);
            break;
        case 2:
            if (f > 0 && Rand(1, 800) == 1) cough();
            p->stamina -= f * 0.1f;
            break;
        case 3:
            if (grows) G.scp1025[i] += f * 0.0005f;
            if (G.scp1025[i] > 20.0f) {
                if (G.scp1025[i] - f <= 20.0f) player_msg("The pain in your stomach is becoming unbearable.", 4);
                p->stamina -= f * 0.3f;
            } else if (G.scp1025[i] > 10.0f && G.scp1025[i] - f <= 10.0f)
                player_msg("Your stomach is aching.", 4);
            break;
        case 4:
            if (p->stamina < 35.0f) {
                if (Rand(1, (int)(140.0f + p->stamina * 8.0f)) == 1) cough();
                p->curr_speed = curve_value(0, p->curr_speed, 10.0f + p->stamina * 15.0f);
            }
            break;
        case 5:
            if (grows) G.scp1025[i] += f * 0.35f;
            if (G.scp1025[i] > 110.0f) {
                p->heartbeat_rate = 0;
                p->blur_timer = maxf(p->blur_timer, 500.0f);
                if (G.scp1025[i] > 140.0f)
                    player_kill("\"He died of a cardiac arrest after reading SCP-1025, that's for sure. Is there such a thing as psychosomatic "
                                "cardiac arrest, or does SCP-1025 have some anomalous properties we are not yet aware of?\"");
            } else {
                p->heartbeat_rate = maxf(p->heartbeat_rate, 70.0f + G.scp1025[i]);
                p->heartbeat_volume = 1.0f;
            }
            break;
        }
    }
}

void player_cure(void)
{
    Player *p = &G.pl;
    int i;
    p->injuries = 0;
    p->bloodloss = 0;
    p->infect = 0;
    p->stamina = 100;
    p->blur_timer = 0;
    for (i = 0; i < 6; i++) G.scp1025[i] = 0;
    if (p->stamina_effect > 1.0f) { p->stamina_effect = 1.0f; p->stamina_effect_timer = 0; }
    scp294_cure();
}

static void step_sound(int run, float vol)
{
    Player *p = &G.pl;
    Sound *s;
    p->step_metal = G.w ? world_floor_metal(G.w, p->pos) : 0;
    if (p->curr_step_sfx == 1) s = g_step_pd[Rand(0, 2)];
    else if (p->curr_step_sfx == 2) s = g_step_forest[Rand(0, 2)];
    else s = g_step[p->step_metal ? 1 : 0][run][Rand(0, 7)];
    snd_play(s, vol, 0, 0);
}

void player_update(void)
{
    Player *p = &G.pl;
    const Input *in = &G.in;
    float f = G.fps_factor, speed = 0.018f, sprint = 1.0f, temp2, move_angle = 0;
    int moving = 0, sprinting = 0;
    float mx = in->lx, my = in->ly;
    CollResult cr;
    vec3 vel;

    if (p->kill_timer < 0) {
        p->blur_timer = fabsf(p->kill_timer * 5.0f);   /* (BlurTimer = Abs(KillTimer*5)) */
        p->kill_timer -= f * 0.8f;
        death_camera(f);
        return;
    }
    if (p->fall_timer < 0) death_camera(f);
    else g_dead = 0;
    if (!p->playable || G.in_menu || G.is_zombie) { mx = my = 0; }
    if (G.is_zombie) p->crouch = 0;
    if (p->superman && !G.in_menu) {

        speed *= 3.0f;
        p->superman_timer += f;
        p->camera_shake = sinf(p->superman_timer / 5.0f * DEG2RAD) * (p->superman_timer / 1500.0f);
        if (p->superman_timer > 70.0f * 50.0f)
            player_kill("A Class D jumpsuit found in [DATA REDACTED]. Upon further examination, the jumpsuit was found to be filled with 12.5 kilograms of blue ash-like substance. Chemical analysis of the substance remains non-conclusive. Most likely related to SCP-914.");
        else
            p->blur_timer = 500;
    }

    if (p->curr_speed > 0) p->stamina = minf(p->stamina + 0.15f * f / 1.25f, 100.0f);
    else p->stamina = minf(p->stamina + 0.15f * f * 1.25f, 100.0f);
    if (p->stamina_effect_timer > 0) p->stamina_effect_timer -= f / 70.0f;
    else p->stamina_effect = 1.0f;
    if (G.wearing_714) p->stamina = minf(p->stamina, 10.0f);
    if (G.wearing_vest == 2) p->stamina = minf(p->stamina, 60.0f);
    if ((G.wearing_gasmask || G.wearing_hazmat || G.wearing_1499) && !G.wearing_714) {

        if (G.wearing_gasmask == 2 || G.wearing_1499 == 2 || G.wearing_hazmat == 2) p->stamina = minf(100.0f, p->stamina + (100.0f - p->stamina) * 0.01f * f);
    }
    if (G.wearing_hazmat == 1) p->stamina = minf(p->stamina, 60.0f);

    sprinting = (in->held & BTN_R) && p->playable && !G.in_menu && !G.is_zombie;
    if (sprinting && p->curr_step_sfx != 1) {
        int gas = G.wearing_gasmask || G.wearing_1499;
        if (p->stamina < 5.0f) {
            if (!ch_playing(p->breath_ch)) p->breath_ch = snd_play(g_breath[gas][0], 1.0f, 0, 0);
        } else if (p->stamina < 50.0f) {
            if (!ch_playing(p->breath_ch)) p->breath_ch = snd_play(g_breath[gas][Rand(1, 3)], minf((70.0f - p->stamina) / 70.0f, 1.0f), 0, 0);
        }
    }

    if (fabsf(p->crouch_state - (float)p->crouch) < 0.001f) p->crouch_state = (float)p->crouch;
    else p->crouch_state = curve_value((float)p->crouch, p->crouch_state, 10.0f);
    if ((in->pressed & (BTN_SQUARE | BTN_DOWN)) && p->playable && !G.in_menu && !G.is_zombie) p->crouch = !p->crouch;

    if (in_pocket_deep()) p->stamina = 0;
    if (!p->noclip) {
        if ((fabsf(mx) > 0.05f || fabsf(my) > 0.05f) || p->force_move > 0) {
            if (!p->crouch && sprinting && p->stamina > 0.0f) {
                sprint = 2.5f;
                p->stamina -= f * 0.4f * p->stamina_effect;
                if (p->stamina <= 0) p->stamina = -20.0f;
            }
            if (in_pocket_deep()) sprint = 0.015f / 0.018f;
            {
                float prev = fmodf(p->shake, 360.0f);
                if (!p->unable_to_move) p->shake = fmodf(p->shake + f * minf(sprint, 1.5f) * 7.0f, 720.0f);
                if (prev < 180.0f && fmodf(p->shake, 360.0f) >= 180.0f && p->kill_timer >= 0) {
                    float vol = 1.0f - (float)p->crouch * 0.6f;
                    if (sprint == 1.0f) p->sound_volume = maxf(4.0f, p->sound_volume);
                    else p->sound_volume = maxf(2.5f - (float)p->crouch * 0.6f, p->sound_volume);
                    step_sound(sprint > 1.0f, vol);
                }
            }
        }
    }

    if (p->force_move > 0) speed *= p->force_move;
    temp2 = (speed * sprint) / (1.0f + p->crouch_state);
    temp2 = temp2 / maxf((p->injuries + 3.0f) / 3.0f, 1.0f);
    if (p->injuries > 0.5f) temp2 *= minf(sinf(p->shake / 2.0f * DEG2RAD) + 1.2f, 1.0f);

    if (fabsf(mx) > 0.05f || fabsf(my) > 0.05f) {

        float amt = minf(sqrtf(mx * mx + my * my), 1.0f);
        move_angle = atan2f(-my, mx) * RAD2DEG - 90.0f;
        moving = 1;
        temp2 *= amt;
    } else if (p->force_move > 0) {
        moving = 1;
        move_angle = p->force_angle;
    }
    {
        float angle = wrap_angle(p->yaw + move_angle + 90.0f);
        if (moving) p->curr_speed = curve_value(temp2, p->curr_speed, 20.0f);
        else p->curr_speed = maxf(curve_value(0.0f, p->curr_speed - 0.1f, 1.0f), 0.0f);
        vel = v3(cosf(angle * DEG2RAD) * p->curr_speed * f, 0, sinf(angle * DEG2RAD) * p->curr_speed * f);
    }
    if (p->noclip) {
        vec3 fwd = m4_dir(m4_entity(v3(0, 0, 0), p->pitch, p->yaw, 0, 1, 1, 1), v3(0, 0, 1));
        float s = 0.05f * (sprinting ? 3.0f : 1.0f) * f;
        p->pos = v3mad(p->pos, fwd, -my * s);
        p->pos = v3mad(p->pos, v3(cosf(p->yaw * DEG2RAD), 0, sinf(p->yaw * DEG2RAD)), mx * s);
    } else if (!p->unable_to_move && G.w) {
        int floor = 0;
        CollResult ch;
#ifndef __vita__
        vec3 dbg0 = p->pos, dbg1;
#endif

        p->pos = world_move(G.w, p->pos, 0.15f, 0.30f, vel, &ch);
#ifndef __vita__
        dbg1 = p->pos;
#endif
        if ((ch.hit && ch.low_y < p->pos.y - 0.25f) || ch.ground) {
            if (p->drop_speed < -0.07f) {
                step_sound(0, 1.0f);
                p->sound_volume = maxf(3.0f, p->sound_volume);
            }
            p->drop_speed = 0;
            floor = 1;
        } else {
            float t;
            int can_fall = G.fall_pick_off || world_pick(G.w, p->pos, v3sub(p->pos, v3(0, 10.0f, 0)), &t, NULL);
            p->drop_speed = can_fall ? minf(maxf(p->drop_speed - 0.006f * f, -2.0f), 0.0f) : 0.0f;
        }
        G.fall_pick_off = 0;
        p->pos = world_move(G.w, p->pos, 0.15f, 0.30f, v3(0, p->drop_speed * f, 0), &cr);
#ifndef __vita__
        if (getenv("SCP_DEBUG_MOVE") && G.frame >= atoi(getenv("SCP_DEBUG_MOVE")) && G.frame < atoi(getenv("SCP_DEBUG_MOVE")) + 12)
            plat_log("move %d: %.3f %.3f %.3f + vel %.3f %.3f -> %.3f %.3f %.3f (hit %d low %.3f ground %d) drop %.3f -> %.3f %.3f %.3f (hit %d low %.3f ground %d)",
                     (int)G.frame, dbg0.x, dbg0.y, dbg0.z, vel.x, vel.z, dbg1.x, dbg1.y, dbg1.z, ch.hit, ch.low_y, ch.ground, p->drop_speed * f,
                     p->pos.x, p->pos.y, p->pos.z, cr.hit, cr.low_y, cr.ground);
#endif
        if ((cr.hit && cr.low_y < p->pos.y - 0.25f) || cr.ground) {
            if (p->drop_speed < -0.07f) {
                step_sound(0, 1.0f);
                p->sound_volume = maxf(3.0f, p->sound_volume);
            }
            p->drop_speed = 0;
            floor = 1;
        }
        if (p->drop_speed <= 0.0f) {
            float t;
            vec3 up, low = v3sub(p->pos, v3(0, 0.30f, 0));
            if (world_pick(G.w, p->pos, low, &t, &up) && t < 0.95f && fabsf(up.y) > 0.7f) {
                p->pos.y += 0.30f * (1.0f - t) + 0.002f;
                p->drop_speed = 0;
                floor = 1;
            }
        }
        p->on_ground = (float)floor;
    }
    p->force_move = 0;
    p->unable_to_move = 0;

    if (p->injuries > 1.0f) {
        float before = p->bloodloss;
        p->blur_timer = maxf(maxf(sinf((float)G.time * 10.0f) * p->bloodloss * 30.0f, p->bloodloss * 2.0f * (2.0f - p->crouch_state)), p->blur_timer);
        if (!using427() && G.i427_timer < 70.0f * 360.0f) p->bloodloss = minf(p->bloodloss + (minf(p->injuries, 3.5f) / 300.0f) * f, 100.0f);
        if (before <= 60.0f && p->bloodloss > 60.0f) player_msg("You are feeling faint from the amount of blood you have lost.", 4);
    }
    if (p->bloodloss > 0) {
        if (Rnd(0, 200) < minf(p->injuries, 4.0f) * f) {

            Decal *d = decal_floor(Rand(15, 16), v3(p->pos.x + Rnd(-0.05f, 0.05f), p->pos.y - 0.05f, p->pos.z + Rnd(-0.05f, 0.05f)), 0.6f,
                                   Rnd(0.03f, 0.08f) * minf(p->injuries, 3.0f));
            char rel[40];
            (void)d;
            snprintf(rel, sizeof(rel), "Character/D9341/BloodDrip%d", Rand(0, 2));
            {
                int ch = snd_play(snd_get(rel), Rnd(0.0f, 0.8f), 0, 0);
                ch_set_pitch(ch, Rnd(20000.0f, 30000.0f) / 44100.0f);
            }
        }
        p->curr_zoom = maxf(p->curr_zoom, (sinf((float)G.time * 50.0f) + 1.0f) * p->bloodloss * 0.2f);
        if (p->bloodloss > 60.0f) p->crouch = 1;
        if (p->bloodloss >= 100.0f) { player_kill("Subject D-9341 found dead from blood loss."); p->heartbeat_volume = 0; }
        else if (p->bloodloss > 80.0f) {
            p->heartbeat_rate = maxf(150.0f - (p->bloodloss - 80.0f) * 5.0f, p->heartbeat_rate);
            p->heartbeat_volume = maxf(p->heartbeat_volume, 0.75f + (p->bloodloss - 80.0f) * 0.0125f);
        } else if (p->bloodloss > 35.0f) {
            p->heartbeat_rate = maxf(70.0f + p->bloodloss, p->heartbeat_rate);
            p->heartbeat_volume = maxf(p->heartbeat_volume, (p->bloodloss - 35.0f) / 60.0f);
        }
    }
    if (p->heal_timer > 0) {
        p->heal_timer -= f / 70.0f;
        p->bloodloss = minf(p->bloodloss + (2.0f / 400.0f) * f, 100.0f);
        p->injuries = maxf(p->injuries - (f / 70.0f) / 30.0f, 0.0f);
    }

    if (p->playable && !G.in_menu) {
        if (in->pressed & BTN_L) p->blink_timer = 0;
        if ((in->held & BTN_L) && p->blink_timer < -10.0f) p->blink_timer = -10.0f;
    }

    {
        float dark = 0.0f;
        if (p->sanity < 0) {
            if (!G.sanity_hold) p->sanity = minf(p->sanity + f, 0.0f);
            if (p->sanity < -200.0f) {
                dark = maxf(minf((-p->sanity - 200.0f) / 700.0f, 0.6f), dark);
                if (p->kill_timer >= 0) {
                    p->heartbeat_volume = minf(fabsf(p->sanity + 200.0f) / 500.0f, 1.0f);
                    p->heartbeat_rate = maxf(70.0f + fabsf(p->sanity + 200.0f) / 6.0f, p->heartbeat_rate);
                }
            }
        }
        G.sanity_hold = 0;
        if (p->eye_stuck > 0) {
            float before = p->eye_stuck;
            p->blink_timer = p->blink_freq;
            p->eye_stuck = maxf(p->eye_stuck - f, 0.0f);
            if (p->eye_stuck < 9000.0f) p->blur_timer = maxf(p->blur_timer, (9000.0f - p->eye_stuck) * 0.5f);
            if (p->eye_stuck < 6000.0f) dark = minf(maxf(dark, (6000.0f - p->eye_stuck) / 5000.0f), 1.0f);
            if (p->eye_stuck < 9000.0f && before >= 9000.0f) player_msg("The eyedrops are causing your eyes to tear up.", 6);
        }
        if (p->blink_timer < 0) {
            if (p->blink_timer > -5.0f) dark = maxf(dark, sinf(fabsf(p->blink_timer * 18.0f) * DEG2RAD));
            else if (p->blink_timer > -15.0f) dark = 1.0f;
            else dark = maxf(dark, fabsf(sinf(p->blink_timer * 18.0f * DEG2RAD)));
            if (p->blink_timer <= -20.0f) {

                p->blink_freq = G.set.difficulty >= 2 ? Rnd(420, 630) : (G.set.difficulty == 1 ? Rnd(455, 665) : Rnd(490, 700));
                p->blink_timer = p->blink_freq;
            }
            p->blink_timer -= f;
        } else {
            p->blink_timer -= f * 0.6f * p->blink_effect;
            if (p->eye_irritation > 0) p->blink_timer -= minf(p->eye_irritation / 100.0f + 1.0f, 4.0f) * f;
        }
        p->eye_irritation = maxf(0.0f, p->eye_irritation - f);
        if (p->blink_effect_timer > 0) p->blink_effect_timer -= f / 70.0f;
        else p->blink_effect = 1.0f;
        if (p->fall_timer < 0) {
            p->blur_timer = fabsf(p->fall_timer * 10.0f);
            dark = maxf(dark, minf(fabsf(p->fall_timer / 400.0f), 1.0f));
        }
        p->dark = dark;
    }

    if (p->kill_timer >= 0) afflictions(p, f);

    if (p->heartbeat_volume > 0) {
        if (p->heartbeat_timer <= 0) {
            snd_play(snd_get("Character/D9341/Heartbeat"), p->heartbeat_volume, 0, 0);
            p->heartbeat_timer = 70.0f * (60.0f / maxf(p->heartbeat_rate, 1.0f));
        } else
            p->heartbeat_timer -= f;
        p->heartbeat_volume = maxf(p->heartbeat_volume - f * 0.05f, 0.0f);
    }
    p->sound_volume = maxf(0.0f, p->sound_volume - 0.1f * f);
    p->camera_shake = maxf(p->camera_shake - f / 10.0f, 0.0f);
    p->curr_zoom = maxf(p->curr_zoom - f, 0.0f);
    p->blur_timer = maxf(0.0f, p->blur_timer - f);
    if (p->msg_timer > 0) p->msg_timer -= f;

    push_from_npcs();

    if (p->playable && !G.in_menu) {
        float sens = 0.6f + G.set.sensitivity * 1.6f;
        float rx = in->rx, ry = in->ry * (G.set.invert_y ? -1.0f : 1.0f);
        float k = 1.0f / (1.0f + (float)(G.wearing_vest != 0));
        rx = signf(rx) * rx * rx;
        ry = signf(ry) * ry * ry;
        g_look_x = ease(rx, g_look_x, 6.0f);
        g_look_y = ease(ry, g_look_y, 6.0f);
        rx = g_look_x;
        ry = g_look_y;
        p->yaw = wrap_angle(p->yaw - rx * 3.2f * sens * f * k - in->mdx * 0.15f * sens * k);
        p->pitch = clampf(p->pitch + ry * 2.4f * sens * f * k + in->mdy * 0.15f * sens * k, -70.0f, 70.0f);
    }
}

void player_camera(vec3 *eye, float *pitch, float *yaw, float *roll)
{
    Player *p = &G.pl;
    float up = (sinf(p->shake * DEG2RAD) / (20.0f + p->crouch_state * 20.0f)) * 0.6f;
    if (G.cam_ovr) { *eye = G.cam_eye; *pitch = G.cam_pitch; *yaw = G.cam_yaw; *roll = G.cam_roll; return; }
    if (g_dead && (p->kill_timer < 0 || p->fall_timer < 0)) { *eye = g_head; *pitch = g_death_pitch; *yaw = g_death_yaw; *roll = g_death_roll; return; }
    float r = maxf(minf(sinf(p->shake / 2.0f * DEG2RAD) * 2.5f * minf(p->injuries + 0.25f, 3.0f), 8.0f), -8.0f);
    float shake = p->camera_shake;
    *eye = v3add(p->pos, v3(0, up + player_eye_height(), 0));
    *pitch = wrap_angle(p->pitch + (shake > 0 ? Rnd(-shake, shake) : 0.0f));
    if (*pitch > 180.0f) *pitch -= 360.0f;
    *yaw = wrap_angle(p->yaw + (shake > 0 ? Rnd(-shake, shake) : 0.0f));
    *roll = r * 0.5f + p->roll;
    if (in_pocket_deep()) *roll += sinf((float)G.time * 1000.0f / 150.0f * DEG2RAD) * 30.0f;
}
