/*
 * Crossy Brick - Isometric Voxel Arcade Game for Trimui Brick Pro (1024x768, ARM64 Linux)
 * Built with pure SDL2 (No external image, font, or audio assets required)
 *
 * Controls (Trimui Brick Pro Gamepad + Keyboard fallback):
 *   D-Pad / Analog Stick / Arrow Keys : Hop Up/Down/Left/Right (or navigate menus)
 *   A Button / Enter / Space          : Hop Forward / Confirm / Select Letter
 *   B Button / Backspace / Esc        : Skip Name Entry / Back / Quit from Title
 *   Y Button                          : View High Scores from Title
 *   Start / Menu                      : Pause / Resume
 */

#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>
#include <time.h>

#define SCREEN_W 1024
#define SCREEN_H 768
#define SAMPLE_RATE 44100

/* Grid & World Constants */
#define LANE_COLS 13          /* Playable columns: 0..12 (center is 6) */
#define VISIBLE_LANES 26
#define MAX_LANE_ENTITIES 8
#define MAX_PARTICLES 80
#define MAX_HIGHSCORES 10
#define NAME_LEN 6            /* 6-character arcade name */
#define HIGHSCORE_FILE "crossy_brick_scores.dat"

/* Isometric Projection Constants */
#define TILE_W 64.0f
#define TILE_H 36.0f
#define ELEV_SCALE 1.0f

typedef enum {
    STATE_TITLE = 0,
    STATE_PLAYING,
    STATE_PAUSED,
    STATE_GAMEOVER_ENTRY,
    STATE_HIGHSCORES
} GameState;

typedef enum {
    LANE_GRASS = 0,
    LANE_ROAD,
    LANE_RIVER,
    LANE_RAIL
} LaneType;

typedef struct {
    float x;          /* Grid X coordinate (can be fractional) */
    float width;      /* Width in grid units */
    int variant;      /* Color/type variant (car, truck, log, lilypad, tree, rock) */
    bool active;
} Entity;

typedef struct {
    int index;        /* World row index (0 = start, increases forward) */
    LaneType type;
    float speed;      /* Grid units per second (+ right, - left) */
    int dir;          /* -1 or +1 */
    Entity entities[MAX_LANE_ENTITIES];
    int entity_count;
    /* Rail specific */
    float rail_timer;
    bool train_warning;
    bool train_passing;
    float train_x;
    /* Coin on lane */
    bool has_coin;
    int coin_col;
    bool coin_collected;
} Lane;

typedef struct {
    float x;          /* Current visual grid X */
    float y;          /* Current visual grid Y (row) */
    float z;          /* Jump height in pixels */
    int target_col;
    int target_row;
    int start_col;
    int start_row;
    bool hopping;
    float hop_timer;
    float hop_duration;
    int facing;       /* 0: Up(N), 1: Right(E), 2: Down(S), 3: Left(W) */
    bool alive;
    float squash;     /* Squash & stretch factor */
    int death_type;   /* 0: none, 1: squished, 2: splash, 3: eagle */
    float death_timer;
} Player;

typedef struct {
    float x, y, z;
    float vx, vy, vz;
    Uint8 r, g, b;
    float life;
    float max_life;
} Particle;

typedef struct {
    char name[NAME_LEN + 1];
    int score;
    int coins;
} HighScoreEntry;

/* Procedural Audio Synthesizer */
typedef struct {
    float freq;
    float end_freq;
    float duration;
    float elapsed;
    float volume;
    int wave_type; /* 0: square, 1: triangle, 2: noise */
    bool active;
} SoundEffect;

#define MAX_SFX 8
static SoundEffect sfx_pool[MAX_SFX];
static SDL_AudioDeviceID audio_dev = 0;

/* 5x7 Bitmap Font for crisp pixel rendering at any scale */
static const uint8_t FONT_5X7[][5] = {
    /* 0: Space */ {0x00,0x00,0x00,0x00,0x00},
    /* 1: ! */     {0x00,0x00,0x5F,0x00,0x00},
    /* 2: - */     {0x08,0x08,0x08,0x08,0x08},
    /* 3: . */     {0x00,0x60,0x60,0x00,0x00},
    /* 4: / */     {0x20,0x10,0x08,0x04,0x02},
    /* 5: 0 */     {0x3E,0x51,0x49,0x45,0x3E},
    /* 6: 1 */     {0x00,0x42,0x7F,0x40,0x00},
    /* 7: 2 */     {0x42,0x61,0x51,0x49,0x46},
    /* 8: 3 */     {0x21,0x41,0x45,0x4B,0x31},
    /* 9: 4 */     {0x18,0x14,0x12,0x7F,0x10},
    /* 10: 5 */    {0x27,0x45,0x45,0x45,0x39},
    /* 11: 6 */    {0x3C,0x4A,0x49,0x49,0x30},
    /* 12: 7 */    {0x01,0x71,0x09,0x05,0x03},
    /* 13: 8 */    {0x36,0x49,0x49,0x49,0x36},
    /* 14: 9 */    {0x06,0x49,0x49,0x29,0x1E},
    /* 15: : */    {0x00,0x36,0x36,0x00,0x00},
    /* 16: < */    {0x08,0x14,0x22,0x41,0x00},
    /* 17: > */    {0x00,0x41,0x22,0x14,0x08},
    /* 18: A */    {0x7E,0x11,0x11,0x11,0x7E},
    /* 19: B */    {0x7F,0x49,0x49,0x49,0x36},
    /* 20: C */    {0x3E,0x41,0x41,0x41,0x22},
    /* 21: D */    {0x7F,0x41,0x41,0x22,0x1C},
    /* 22: E */    {0x7F,0x49,0x49,0x49,0x41},
    /* 23: F */    {0x7F,0x09,0x09,0x09,0x01},
    /* 24: G */    {0x3E,0x41,0x49,0x49,0x7A},
    /* 25: H */    {0x7F,0x08,0x08,0x08,0x7F},
    /* 26: I */    {0x00,0x41,0x7F,0x41,0x00},
    /* 27: J */    {0x20,0x40,0x41,0x3F,0x01},
    /* 28: K */    {0x7F,0x08,0x14,0x22,0x41},
    /* 29: L */    {0x7F,0x40,0x40,0x40,0x40},
    /* 30: M */    {0x7F,0x02,0x0C,0x02,0x7F},
    /* 31: N */    {0x7F,0x04,0x08,0x10,0x7F},
    /* 32: O */    {0x3E,0x41,0x41,0x41,0x3E},
    /* 33: P */    {0x7F,0x09,0x09,0x09,0x06},
    /* 34: Q */    {0x3E,0x41,0x51,0x21,0x5E},
    /* 35: R */    {0x7F,0x09,0x19,0x29,0x46},
    /* 36: S */    {0x46,0x49,0x49,0x49,0x31},
    /* 37: T */    {0x01,0x01,0x7F,0x01,0x01},
    /* 38: U */    {0x3F,0x40,0x40,0x40,0x3F},
    /* 39: V */    {0x1F,0x20,0x40,0x20,0x1F},
    /* 40: W */    {0x3F,0x40,0x38,0x40,0x3F},
    /* 41: X */    {0x63,0x14,0x08,0x14,0x63},
    /* 42: Y */    {0x07,0x08,0x70,0x08,0x07},
    /* 43: Z */    {0x61,0x51,0x49,0x45,0x43},
    /* 44: _ */    {0x40,0x40,0x40,0x40,0x40},
    /* 45: [ */    {0x00,0x7F,0x41,0x41,0x00},
    /* 46: ] */    {0x00,0x41,0x41,0x7F,0x00}
};

static int font_index(char c) {
    if (c == ' ') return 0;
    if (c == '!') return 1;
    if (c == '-') return 2;
    if (c == '.') return 3;
    if (c == '/') return 4;
    if (c >= '0' && c <= '9') return 5 + (c - '0');
    if (c == ':') return 15;
    if (c == '<') return 16;
    if (c == '>') return 17;
    if (c >= 'A' && c <= 'Z') return 18 + (c - 'A');
    if (c >= 'a' && c <= 'z') return 18 + (c - 'a');
    if (c == '_') return 44;
    if (c == '[') return 45;
    if (c == ']') return 46;
    return 0;
}

static void draw_text(SDL_Renderer *ren, const char *text, int x, int y, int scale, SDL_Color col) {
    SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, col.a);
    int cx = x;
    for (int i = 0; text[i] != '\0'; i++) {
        int idx = font_index(text[i]);
        for (int col_i = 0; col_i < 5; col_i++) {
            uint8_t bits = FONT_5X7[idx][col_i];
            for (int row_i = 0; row_i < 7; row_i++) {
                if (bits & (1 << row_i)) {
                    SDL_Rect r = { cx + col_i * scale, y + row_i * scale, scale, scale };
                    SDL_RenderFillRect(ren, &r);
                }
            }
        }
        cx += 6 * scale;
    }
}

static void draw_text_shadow(SDL_Renderer *ren, const char *text, int x, int y, int scale, SDL_Color col) {
    SDL_Color shadow = { 15, 20, 30, 220 };
    draw_text(ren, text, x + scale, y + scale, scale, shadow);
    draw_text(ren, text, x, y, scale, col);
}

static int text_width(const char *text, int scale) {
    int len = (int)strlen(text);
    if (len == 0) return 0;
    return (len * 6 - 1) * scale;
}

static void draw_text_centered(SDL_Renderer *ren, const char *text, int cx, int y, int scale, SDL_Color col) {
    int w = text_width(text, scale);
    draw_text_shadow(ren, text, cx - w / 2, y, scale, col);
}

/* Audio Callback & Helper */
static void audio_callback(void *userdata, Uint8 *stream, int len) {
    (void)userdata;
    int16_t *buf = (int16_t *)stream;
    int samples = len / sizeof(int16_t);
    for (int i = 0; i < samples; i++) {
        float mix = 0.0f;
        for (int s = 0; s < MAX_SFX; s++) {
            if (!sfx_pool[s].active) continue;
            float t = sfx_pool[s].elapsed / sfx_pool[s].duration;
            if (t >= 1.0f) {
                sfx_pool[s].active = false;
                continue;
            }
            float f = sfx_pool[s].freq + (sfx_pool[s].end_freq - sfx_pool[s].freq) * t;
            float phase = fmodf(sfx_pool[s].elapsed * f, 1.0f);
            float sample = 0.0f;
            if (sfx_pool[s].wave_type == 0) {
                sample = (phase < 0.5f) ? 1.0f : -1.0f;
            } else if (sfx_pool[s].wave_type == 1) {
                sample = 1.0f - 4.0f * fabsf(phase - 0.5f);
            } else {
                sample = ((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f;
            }
            float env = 1.0f - t;
            mix += sample * sfx_pool[s].volume * env;
            sfx_pool[s].elapsed += 1.0f / (float)SAMPLE_RATE;
        }
        if (mix > 0.8f) mix = 0.8f;
        if (mix < -0.8f) mix = -0.8f;
        buf[i] = (int16_t)(mix * 16000.0f);
    }
}

static void play_sfx(float f0, float f1, float dur, float vol, int wave) {
    if (!audio_dev) return;
    SDL_LockAudioDevice(audio_dev);
    for (int i = 0; i < MAX_SFX; i++) {
        if (!sfx_pool[i].active) {
            sfx_pool[i].freq = f0;
            sfx_pool[i].end_freq = f1;
            sfx_pool[i].duration = dur;
            sfx_pool[i].elapsed = 0.0f;
            sfx_pool[i].volume = vol;
            sfx_pool[i].wave_type = wave;
            sfx_pool[i].active = true;
            break;
        }
    }
    SDL_UnlockAudioDevice(audio_dev);
}

/* Isometric Polygon & Voxel Rendering Primitives */
static void fill_quad(SDL_Renderer *ren, SDL_Point p0, SDL_Point p1, SDL_Point p2, SDL_Point p3, SDL_Color c) {
    SDL_Vertex verts[4];
    verts[0].position = (SDL_FPoint){ (float)p0.x, (float)p0.y };
    verts[1].position = (SDL_FPoint){ (float)p1.x, (float)p1.y };
    verts[2].position = (SDL_FPoint){ (float)p2.x, (float)p2.y };
    verts[3].position = (SDL_FPoint){ (float)p3.x, (float)p3.y };
    for (int i = 0; i < 4; i++) {
        verts[i].color = c;
        verts[i].tex_coord = (SDL_FPoint){ 0.0f, 0.0f };
    }
    int indices[6] = { 0, 1, 2, 0, 2, 3 };
    SDL_RenderGeometry(ren, NULL, verts, 4, indices, 6);
}

static SDL_Color shade_color(SDL_Color c, float factor) {
    int r = (int)(c.r * factor);
    int g = (int)(c.g * factor);
    int b = (int)(c.b * factor);
    if (r > 255) r = 255; if (r < 0) r = 0;
    if (g > 255) g = 255; if (g < 0) g = 0;
    if (b > 255) b = 255; if (b < 0) b = 0;
    return (SDL_Color){ (Uint8)r, (Uint8)g, (Uint8)b, c.a };
}

/* Convert world grid (gx, gy, gz) to screen coordinates */
static float cam_x = 6.0f;
static float cam_y = 2.0f;

static SDL_Point world_to_screen(float gx, float gy, float gz) {
    float rx = gx - cam_x;
    float ry = gy - cam_y;
    /* Tilted isometric perspective */
    float sx = (SCREEN_W * 0.5f) + (rx - ry * 0.35f) * TILE_W;
    float sy = (SCREEN_H * 0.72f) - (ry * TILE_H) + (rx * 6.0f) - gz;
    return (SDL_Point){ (int)sx, (int)sy };
}

/* Draw a 3D Voxel Box centered around (gx, gy) on base z, with size (wx, wy, wz) */
static void draw_voxel_box(SDL_Renderer *ren, float gx, float gy, float gz,
                           float wx, float wy, float wz, SDL_Color base_col) {
    float hx = wx * 0.5f;
    float hy = wy * 0.5f;

    /* Bottom 4 corners */
    SDL_Point b_fl = world_to_screen(gx - hx, gy - hy, gz); /* front-left */
    SDL_Point b_fr = world_to_screen(gx + hx, gy - hy, gz); /* front-right */
    SDL_Point b_br = world_to_screen(gx + hx, gy + hy, gz); /* back-right */

    /* Top 4 corners */
    SDL_Point t_fl = world_to_screen(gx - hx, gy - hy, gz + wz);
    SDL_Point t_fr = world_to_screen(gx + hx, gy - hy, gz + wz);
    SDL_Point t_br = world_to_screen(gx + hx, gy + hy, gz + wz);
    SDL_Point t_bl = world_to_screen(gx - hx, gy + hy, gz + wz);

    SDL_Color top_c   = base_col;
    SDL_Color front_c = shade_color(base_col, 0.78f);
    SDL_Color right_c = shade_color(base_col, 0.62f);

    /* Front face (-Y) */
    fill_quad(ren, b_fl, b_fr, t_fr, t_fl, front_c);
    /* Right face (+X) */
    fill_quad(ren, b_fr, b_br, t_br, t_fr, right_c);
    /* Top face (+Z) */
    fill_quad(ren, t_fl, t_fr, t_br, t_bl, top_c);
}

/* High Score Persistence & Sorting */
static HighScoreEntry high_scores[MAX_HIGHSCORES];

static void init_default_scores(void) {
    const char *names[MAX_HIGHSCORES] = {
        "BRICK ", "CLUCK ", "HOPPER", "ARCADE", "TRIMUI",
        "VOXEL ", "PIXEL ", "ACE   ", "NOVA  ", "ROOKIE"
    };
    int scores[MAX_HIGHSCORES] = { 120, 95, 80, 65, 50, 40, 30, 20, 12, 5 };
    for (int i = 0; i < MAX_HIGHSCORES; i++) {
        strncpy(high_scores[i].name, names[i], NAME_LEN);
        high_scores[i].name[NAME_LEN] = '\0';
        high_scores[i].score = scores[i];
        high_scores[i].coins = scores[i] / 4;
    }
}

static void load_high_scores(void) {
    FILE *f = fopen(HIGHSCORE_FILE, "rb");
    if (!f) {
        init_default_scores();
        return;
    }
    size_t read = fread(high_scores, sizeof(HighScoreEntry), MAX_HIGHSCORES, f);
    fclose(f);
    if (read != MAX_HIGHSCORES) {
        init_default_scores();
    }
}

static void save_high_scores(void) {
    FILE *f = fopen(HIGHSCORE_FILE, "wb");
    if (!f) return;
    fwrite(high_scores, sizeof(HighScoreEntry), MAX_HIGHSCORES, f);
    fclose(f);
}

static bool qualifies_for_highscore(int score) {
    return score > high_scores[MAX_HIGHSCORES - 1].score;
}

static int insert_high_score(const char *name, int score, int coins) {
    int rank = -1;
    for (int i = 0; i < MAX_HIGHSCORES; i++) {
        if (score > high_scores[i].score) {
            rank = i;
            break;
        }
    }
    if (rank == -1) return -1;

    for (int j = MAX_HIGHSCORES - 1; j > rank; j--) {
        high_scores[j] = high_scores[j - 1];
    }
    strncpy(high_scores[rank].name, name, NAME_LEN);
    high_scores[rank].name[NAME_LEN] = '\0';
    high_scores[rank].score = score;
    high_scores[rank].coins = coins;
    save_high_scores();
    return rank;
}

/* Global Game State */
static GameState state = STATE_TITLE;
static Lane lanes[VISIBLE_LANES];
static Player player;
static Particle particles[MAX_PARTICLES];
static int score = 0;
static int coins_collected = 0;
static int max_row_reached = 0;
static float idle_timer = 0.0f;
static float screen_shake = 0.0f;
static float title_bob = 0.0f;

/* Game Over Name Entry State */
static char entry_name[NAME_LEN + 1] = "PLAYER";
static int entry_cursor = 0;      /* 0..NAME_LEN-1 for letters, NAME_LEN = SAVE, NAME_LEN+1 = SKIP */
static bool is_new_record = false;
static int last_saved_rank = -1;
static int gameover_menu_choice = 0; /* 0 = Play Again, 1 = High Scores, 2 = Title */
static bool score_processed = false;

static const char CHARSET[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789- ";
static int charset_len = 38;

static int char_to_set_idx(char c) {
    for (int i = 0; i < charset_len; i++) {
        if (CHARSET[i] == c) return i;
    }
    return 0;
}

/* Particles */
static void spawn_particles(float gx, float gy, float gz, SDL_Color col, int count) {
    int spawned = 0;
    for (int i = 0; i < MAX_PARTICLES && spawned < count; i++) {
        if (particles[i].life <= 0.0f) {
            particles[i].x = gx;
            particles[i].y = gy;
            particles[i].z = gz;
            particles[i].vx = (((float)rand() / RAND_MAX) - 0.5f) * 6.0f;
            particles[i].vy = (((float)rand() / RAND_MAX) - 0.5f) * 6.0f;
            particles[i].vz = 40.0f + ((float)rand() / RAND_MAX) * 80.0f;
            particles[i].r = col.r;
            particles[i].g = col.g;
            particles[i].b = col.b;
            particles[i].max_life = 0.45f + ((float)rand() / RAND_MAX) * 0.35f;
            particles[i].life = particles[i].max_life;
            spawned++;
        }
    }
}

/* Procedural Lane Generation */
static void generate_lane(Lane *l, int index) {
    memset(l, 0, sizeof(Lane));
    l->index = index;

    if (index <= 2) {
        l->type = LANE_GRASS;
        /* Safe starting zone with border trees only */
        for (int c = 0; c < LANE_COLS; c++) {
            if (c == 0 || c == LANE_COLS - 1) {
                Entity *e = &l->entities[l->entity_count++];
                e->x = (float)c;
                e->width = 1.0f;
                e->variant = (c + index) % 2;
                e->active = true;
            }
        }
        return;
    }

    int diff = index / 15;
    if (diff > 6) diff = 6;

    int roll = rand() % 100;
    if (roll < 30) {
        l->type = LANE_GRASS;
    } else if (roll < 68) {
        l->type = LANE_ROAD;
    } else if (roll < 90) {
        l->type = LANE_RIVER;
    } else {
        l->type = LANE_RAIL;
    }

    l->dir = (rand() % 2 == 0) ? 1 : -1;

    if (l->type == LANE_GRASS) {
        /* Place trees/rocks, always leaving center path open */
        int safe_col = 3 + (rand() % (LANE_COLS - 6));
        for (int c = 0; c < LANE_COLS; c++) {
            if (c == safe_col) continue;
            bool place = (c == 0 || c == LANE_COLS - 1) ? (rand() % 100 < 85) : (rand() % 100 < 28);
            if (place && l->entity_count < MAX_LANE_ENTITIES) {
                Entity *e = &l->entities[l->entity_count++];
                e->x = (float)c;
                e->width = 1.0f;
                e->variant = rand() % 3; /* 0,1 = pine/oak tree, 2 = boulder */
                e->active = true;
            }
        }
    } else if (l->type == LANE_ROAD) {
        l->speed = l->dir * (2.2f + ((float)(rand() % 25) / 10.0f) + diff * 0.45f);
        int count = 2 + (rand() % 2);
        float spacing = (float)(LANE_COLS + 4) / (float)count;
        float offset = (float)(rand() % 6);
        for (int i = 0; i < count && l->entity_count < MAX_LANE_ENTITIES; i++) {
            Entity *e = &l->entities[l->entity_count++];
            e->x = -2.0f + offset + i * spacing;
            e->variant = rand() % 4; /* 0: red sports, 1: blue sedan, 2: yellow taxi, 3: big truck */
            e->width = (e->variant == 3) ? 2.1f : 1.3f;
            e->active = true;
        }
    } else if (l->type == LANE_RIVER) {
        /* Alternate direction with previous river lane if possible */
        l->speed = l->dir * (1.6f + ((float)(rand() % 18) / 10.0f) + diff * 0.3f);
        int count = 3;
        float spacing = (float)(LANE_COLS + 5) / (float)count;
        float offset = (float)(rand() % 5);
        for (int i = 0; i < count && l->entity_count < MAX_LANE_ENTITIES; i++) {
            Entity *e = &l->entities[l->entity_count++];
            e->x = -2.0f + offset + i * spacing;
            e->width = 2.2f + (float)(rand() % 2);
            e->variant = 0;
            e->active = true;
        }
    } else if (l->type == LANE_RAIL) {
        l->rail_timer = 1.5f + ((float)(rand() % 30) / 10.0f);
        l->train_warning = false;
        l->train_passing = false;
        l->train_x = (l->dir > 0) ? -14.0f : (float)(LANE_COLS + 14);
    }

    /* Random Gold Coin */
    if (l->type != LANE_RAIL && (rand() % 100 < 24)) {
        int cc = 2 + (rand() % (LANE_COLS - 4));
        bool blocked = false;
        if (l->type == LANE_GRASS) {
            for (int i = 0; i < l->entity_count; i++) {
                if ((int)l->entities[i].x == cc) blocked = true;
            }
        }
        if (!blocked) {
            l->has_coin = true;
            l->coin_col = cc;
            l->coin_collected = false;
        }
    }
}

static Lane *get_lane(int row) {
    for (int i = 0; i < VISIBLE_LANES; i++) {
        if (lanes[i].index == row) return &lanes[i];
    }
    return NULL;
}

static void reset_game(void) {
    score = 0;
    coins_collected = 0;
    max_row_reached = 0;
    idle_timer = 0.0f;
    screen_shake = 0.0f;
    score_processed = false;
    last_saved_rank = -1;
    gameover_menu_choice = 0;

    memset(&player, 0, sizeof(Player));
    player.x = 6.0f;
    player.y = 1.0f;
    player.z = 0.0f;
    player.target_col = 6;
    player.target_row = 1;
    player.start_col = 6;
    player.start_row = 1;
    player.alive = true;
    player.squash = 1.0f;
    player.hop_duration = 0.13f;

    cam_x = 6.0f;
    cam_y = 2.0f;

    for (int i = 0; i < VISIBLE_LANES; i++) {
        generate_lane(&lanes[i], i - 3);
    }
    for (int i = 0; i < MAX_PARTICLES; i++) {
        particles[i].life = 0.0f;
    }
}

static bool is_tile_blocked(int col, int row) {
    if (col < 0 || col >= LANE_COLS) return true;
    if (row < max_row_reached - 3) return true;
    Lane *l = get_lane(row);
    if (!l) return true;
    if (l->type == LANE_GRASS) {
        for (int i = 0; i < l->entity_count; i++) {
            if (l->entities[i].active && (int)roundf(l->entities[i].x) == col) {
                return true;
            }
        }
    }
    return false;
}

static void try_hop(int dcol, int drow) {
    if (!player.alive || player.hopping) return;

    if (drow > 0) player.facing = 0;
    else if (dcol > 0) player.facing = 1;
    else if (drow < 0) player.facing = 2;
    else if (dcol < 0) player.facing = 3;

    int cur_col = (int)roundf(player.x);
    int cur_row = (int)roundf(player.y);
    int ncol = cur_col + dcol;
    int nrow = cur_row + drow;

    if (is_tile_blocked(ncol, nrow)) {
        player.squash = 0.78f;
        play_sfx(180.0f, 120.0f, 0.06f, 0.25f, 0);
        return;
    }

    player.start_col = cur_col;
    player.start_row = cur_row;
    player.target_col = ncol;
    player.target_row = nrow;
    player.hopping = true;
    player.hop_timer = 0.0f;
    player.squash = 1.28f;
    idle_timer = 0.0f;

    play_sfx(320.0f, 580.0f, 0.09f, 0.35f, 1);
}

static void trigger_death(int type) {
    if (!player.alive) return;
    player.alive = false;
    player.death_type = type;
    player.death_timer = 0.0f;
    screen_shake = 12.0f;

    if (type == 1) {
        /* Hit by vehicle/train */
        spawn_particles(player.x, player.y, 10.0f, (SDL_Color){255, 255, 255, 255}, 24);
        spawn_particles(player.x, player.y, 10.0f, (SDL_Color){235, 65, 65, 255}, 12);
        play_sfx(220.0f, 45.0f, 0.35f, 0.65f, 2);
    } else if (type == 2) {
        /* Fell in river */
        spawn_particles(player.x, player.y, 4.0f, (SDL_Color){130, 215, 255, 255}, 28);
        play_sfx(400.0f, 90.0f, 0.32f, 0.55f, 2);
    } else {
        /* Swept off screen / Eagle */
        spawn_particles(player.x, player.y, 15.0f, (SDL_Color){255, 210, 80, 255}, 20);
        play_sfx(520.0f, 140.0f, 0.30f, 0.50f, 0);
    }
}

static void enter_gameover_screen(void) {
    state = STATE_GAMEOVER_ENTRY;
    is_new_record = qualifies_for_highscore(score) && score > 0;
    score_processed = false;
    last_saved_rank = -1;
    if (is_new_record) {
        entry_cursor = 0; /* Start on first character of name */
    } else {
        gameover_menu_choice = 0;
    }
}

/* Update Simulation */
static void update_game(float dt) {
    title_bob += dt * 4.0f;

    /* Update particles */
    for (int i = 0; i < MAX_PARTICLES; i++) {
        if (particles[i].life > 0.0f) {
            particles[i].x += particles[i].vx * dt;
            particles[i].y += particles[i].vy * dt;
            particles[i].z += particles[i].vz * dt;
            particles[i].vz -= 220.0f * dt;
            if (particles[i].z < 0.0f) {
                particles[i].z = 0.0f;
                particles[i].vz *= -0.4f;
            }
            particles[i].life -= dt;
        }
    }

    if (screen_shake > 0.0f) {
        screen_shake -= dt * 35.0f;
        if (screen_shake < 0.0f) screen_shake = 0.0f;
    }

    if (state != STATE_PLAYING) return;

    /* Update lanes & entities */
    int lowest_lane = 999999;
    int highest_lane = -999999;
    for (int i = 0; i < VISIBLE_LANES; i++) {
        if (lanes[i].index < lowest_lane) lowest_lane = lanes[i].index;
        if (lanes[i].index > highest_lane) highest_lane = lanes[i].index;
    }

    /* Recycle lanes far behind camera */
    for (int i = 0; i < VISIBLE_LANES; i++) {
        if (lanes[i].index < (int)cam_y - 6) {
            highest_lane++;
            generate_lane(&lanes[i], highest_lane);
        }
    }

    for (int i = 0; i < VISIBLE_LANES; i++) {
        Lane *l = &lanes[i];
        if (l->type == LANE_ROAD || l->type == LANE_RIVER) {
            for (int e = 0; e < l->entity_count; e++) {
                if (!l->entities[e].active) continue;
                l->entities[e].x += l->speed * dt;
                if (l->dir > 0 && l->entities[e].x > LANE_COLS + 3.0f) {
                    l->entities[e].x = -3.5f;
                } else if (l->dir < 0 && l->entities[e].x < -3.5f) {
                    l->entities[e].x = LANE_COLS + 3.0f;
                }
            }
        } else if (l->type == LANE_RAIL) {
            if (!l->train_warning && !l->train_passing) {
                l->rail_timer -= dt;
                if (l->rail_timer <= 0.0f) {
                    l->train_warning = true;
                    l->rail_timer = 1.15f;
                    if (abs(l->index - (int)roundf(player.y)) < 8) {
                        play_sfx(880.0f, 880.0f, 0.12f, 0.25f, 0);
                    }
                }
            } else if (l->train_warning) {
                l->rail_timer -= dt;
                if (l->rail_timer <= 0.0f) {
                    l->train_warning = false;
                    l->train_passing = true;
                    l->train_x = (l->dir > 0) ? -14.0f : (float)(LANE_COLS + 14);
                    if (abs(l->index - (int)roundf(player.y)) < 8) {
                        play_sfx(160.0f, 110.0f, 0.35f, 0.45f, 2);
                    }
                }
            } else if (l->train_passing) {
                l->train_x += l->dir * 34.0f * dt;
                if ((l->dir > 0 && l->train_x > LANE_COLS + 16.0f) ||
                    (l->dir < 0 && l->train_x < -16.0f)) {
                    l->train_passing = false;
                    l->rail_timer = 3.0f + ((float)(rand() % 30) / 10.0f);
                }
            }
        }
    }

    if (!player.alive) {
        player.death_timer += dt;
        if (player.death_timer >= 0.95f) {
            enter_gameover_screen();
        }
        return;
    }

    /* Squash recovery */
    player.squash += (1.0f - player.squash) * 14.0f * dt;

    /* Hop interpolation */
    if (player.hopping) {
        player.hop_timer += dt;
        float t = player.hop_timer / player.hop_duration;
        if (t >= 1.0f) {
            t = 1.0f;
            player.hopping = false;
            player.x = (float)player.target_col;
            player.y = (float)player.target_row;
            player.z = 0.0f;
            player.squash = 0.80f;

            if (player.target_row > max_row_reached) {
                int gained = player.target_row - max_row_reached;
                max_row_reached = player.target_row;
                score += gained;
            }
        } else {
            player.x = player.start_col + (player.target_col - player.start_col) * t;
            player.y = player.start_row + (player.target_row - player.start_row) * t;
            player.z = sinf(t * (float)M_PI) * 26.0f;
        }
    }

    /* Current Lane Interactions */
    int prow = (int)roundf(player.y);
    Lane *cur_lane = get_lane(prow);
    if (cur_lane) {
        /* Coin pickup */
        if (cur_lane->has_coin && !cur_lane->coin_collected) {
            if (fabsf(player.x - (float)cur_lane->coin_col) < 0.65f) {
                cur_lane->coin_collected = true;
                coins_collected++;
                score += 3;
                spawn_particles(player.x, player.y, 16.0f, (SDL_Color){255, 220, 40, 255}, 14);
                play_sfx(780.0f, 1180.0f, 0.14f, 0.40f, 1);
            }
        }

        if (cur_lane->type == LANE_ROAD) {
            for (int e = 0; e < cur_lane->entity_count; e++) {
                Entity *car = &cur_lane->entities[e];
                if (!car->active) continue;
                float half_w = car->width * 0.44f;
                if (fabsf(player.x - car->x) < half_w + 0.28f && player.z < 12.0f) {
                    trigger_death(1);
                    return;
                }
            }
        } else if (cur_lane->type == LANE_RAIL) {
            if (cur_lane->train_passing) {
                if (fabsf(player.x - cur_lane->train_x) < 7.2f) {
                    trigger_death(1);
                    return;
                }
            }
        } else if (cur_lane->type == LANE_RIVER && !player.hopping) {
            bool on_log = false;
            for (int e = 0; e < cur_lane->entity_count; e++) {
                Entity *log = &cur_lane->entities[e];
                if (!log->active) continue;
                float half_w = log->width * 0.52f;
                if (fabsf(player.x - log->x) <= half_w) {
                    on_log = true;
                    player.x += cur_lane->speed * dt;
                    break;
                }
            }
            if (!on_log) {
                trigger_death(2);
                return;
            }
            if (player.x < -0.6f || player.x > (float)LANE_COLS - 0.4f) {
                trigger_death(3);
                return;
            }
        }
    }

    /* Camera Scroll & Inactivity Timeout */
    float auto_scroll = 0.85f + (float)(score / 35) * 0.18f;
    if (auto_scroll > 2.2f) auto_scroll = 2.2f;
    cam_y += auto_scroll * dt;
    if (player.y - 2.2f > cam_y) {
        cam_y += (player.y - 2.2f - cam_y) * 5.0f * dt;
    }
    cam_x += (player.x - cam_x) * 4.5f * dt;

    /* Swept off bottom edge */
    if (player.y < cam_y - 3.6f) {
        trigger_death(3);
        return;
    }

    idle_timer += dt;
    if (idle_timer > 7.5f) {
        trigger_death(3);
        return;
    }
}

/* World & Entity Drawing */
static int cmp_lane_index(const void *a, const void *b) {
    const Lane *la = *(const Lane *const *)a;
    const Lane *lb = *(const Lane *const *)b;
    return lb->index - la->index; /* Back to front (highest row first) */
}

static void draw_chicken(SDL_Renderer *ren, float gx, float gy, float gz, int facing, float squash, bool alive, int death_type) {
    if (!alive && death_type == 2) return; /* Submerged in water */

    float sx = 0.56f / sqrtf(squash);
    float sy = 0.56f / sqrtf(squash);
    float sz = 22.0f * squash;
    if (!alive && death_type == 1) {
        sx = 0.85f;
        sy = 0.85f;
        sz = 3.0f; /* Flattened pancake */
    }

    /* Shadow */
    if (gz > 1.0f) {
        draw_voxel_box(ren, gx, gy, 0.0f, 0.45f, 0.45f, 1.0f, (SDL_Color){25, 35, 25, 140});
    }

    /* Orange Legs */
    if (alive) {
        draw_voxel_box(ren, gx - 0.12f, gy, gz, 0.09f, 0.09f, 5.0f, (SDL_Color){245, 145, 30, 255});
        draw_voxel_box(ren, gx + 0.12f, gy, gz, 0.09f, 0.09f, 5.0f, (SDL_Color){245, 145, 30, 255});
    }

    /* White Body */
    float body_z = alive ? gz + 5.0f : gz;
    draw_voxel_box(ren, gx, gy, body_z, sx, sy, sz, (SDL_Color){250, 250, 255, 255});

    if (!alive) return;

    /* Red Comb on Head */
    draw_voxel_box(ren, gx, gy, body_z + sz, 0.16f, 0.28f, 6.0f, (SDL_Color){230, 45, 55, 255});

    /* Beak & Wattle oriented by facing */
    float bx = gx, by = gy;
    if (facing == 0) by += 0.34f;
    else if (facing == 1) bx += 0.34f;
    else if (facing == 2) by -= 0.34f;
    else if (facing == 3) bx -= 0.34f;

    draw_voxel_box(ren, bx, by, body_z + sz * 0.55f, 0.20f, 0.20f, 5.0f, (SDL_Color){255, 175, 25, 255});
    draw_voxel_box(ren, bx, by, body_z + sz * 0.30f, 0.14f, 0.14f, 4.0f, (SDL_Color){225, 40, 50, 255});
}

static void draw_world(SDL_Renderer *ren) {
    /* Sky / Backdrop gradient */
    SDL_SetRenderDrawColor(ren, 118, 198, 245, 255);
    SDL_RenderClear(ren);

    /* Apply camera shake */
    float orig_cam_x = cam_x;
    float orig_cam_y = cam_y;
    if (screen_shake > 0.0f) {
        cam_x += (((float)rand() / RAND_MAX) - 0.5f) * (screen_shake * 0.02f);
        cam_y += (((float)rand() / RAND_MAX) - 0.5f) * (screen_shake * 0.02f);
    }

    /* Sort lanes back-to-front for proper painter's algorithm occlusion */
    Lane *sorted[VISIBLE_LANES];
    for (int i = 0; i < VISIBLE_LANES; i++) sorted[i] = &lanes[i];
    qsort(sorted, VISIBLE_LANES, sizeof(Lane *), cmp_lane_index);

    int player_row = (int)roundf(player.y);

    for (int i = 0; i < VISIBLE_LANES; i++) {
        Lane *l = sorted[i];
        float gy = (float)l->index;

        /* Draw ground strip (with out-of-bounds margins) */
        for (int c = -4; c < LANE_COLS + 4; c++) {
            bool oob = (c < 0 || c >= LANE_COLS);
            SDL_Color tile_col;
            float tile_h = 8.0f;

            if (l->type == LANE_GRASS) {
                bool alt = ((c + l->index) & 1) != 0;
                tile_col = alt ? (SDL_Color){126, 212, 86, 255} : (SDL_Color){114, 198, 76, 255};
                if (oob) tile_col = shade_color(tile_col, 0.78f);
                tile_h = 10.0f;
            } else if (l->type == LANE_ROAD) {
                tile_col = oob ? (SDL_Color){52, 56, 66, 255} : (SDL_Color){68, 73, 86, 255};
                tile_h = 6.0f;
            } else if (l->type == LANE_RIVER) {
                tile_col = oob ? (SDL_Color){45, 145, 215, 255} : (SDL_Color){64, 178, 248, 255};
                tile_h = 3.0f;
            } else { /* LANE_RAIL */
                tile_col = oob ? (SDL_Color){95, 86, 78, 255} : (SDL_Color){124, 114, 104, 255};
                tile_h = 7.0f;
            }

            draw_voxel_box(ren, (float)c, gy, -tile_h, 1.02f, 1.02f, tile_h, tile_col);

            /* Road dashed lane markings */
            if (l->type == LANE_ROAD && !oob && (c % 2 == 0)) {
                draw_voxel_box(ren, (float)c, gy + 0.45f, 0.0f, 0.45f, 0.08f, 1.0f, (SDL_Color){225, 230, 240, 255});
            }
            /* Railroad wooden ties & steel rails */
            if (l->type == LANE_RAIL) {
                draw_voxel_box(ren, (float)c, gy, 0.0f, 0.35f, 0.85f, 2.0f, (SDL_Color){84, 56, 36, 255});
                draw_voxel_box(ren, (float)c, gy - 0.25f, 2.0f, 1.02f, 0.10f, 2.0f, (SDL_Color){190, 200, 210, 255});
                draw_voxel_box(ren, (float)c, gy + 0.25f, 2.0f, 1.02f, 0.10f, 2.0f, (SDL_Color){190, 200, 210, 255});
            }
        }

        /* Rail signal light on left edge */
        if (l->type == LANE_RAIL) {
            draw_voxel_box(ren, -0.6f, gy, 0.0f, 0.16f, 0.16f, 24.0f, (SDL_Color){50, 55, 65, 255});
            SDL_Color lamp = l->train_warning ? (SDL_Color){255, 45, 45, 255} : (SDL_Color){60, 220, 95, 255};
            draw_voxel_box(ren, -0.6f, gy, 24.0f, 0.28f, 0.28f, 8.0f, lamp);
        }

        /* Draw Coin */
        if (l->has_coin && !l->coin_collected) {
            float spin = 0.25f + 0.15f * fabsf(sinf(title_bob * 1.5f + l->index));
            float bob = 6.0f + sinf(title_bob * 1.5f + l->index) * 3.0f;
            draw_voxel_box(ren, (float)l->coin_col, gy, bob, spin, 0.36f, 12.0f, (SDL_Color){255, 215, 30, 255});
        }

        /* Draw Lane Entities */
        if (l->type == LANE_GRASS) {
            for (int e = 0; e < l->entity_count; e++) {
                Entity *ent = &l->entities[e];
                if (!ent->active) continue;
                if (ent->variant == 2) {
                    /* Boulder */
                    draw_voxel_box(ren, ent->x, gy, 0.0f, 0.78f, 0.72f, 16.0f, (SDL_Color){145, 152, 162, 255});
                } else {
                    /* Voxel Tree */
                    draw_voxel_box(ren, ent->x, gy, 0.0f, 0.32f, 0.32f, 14.0f, (SDL_Color){120, 78, 44, 255});
                    SDL_Color leaves = (ent->variant == 0) ? (SDL_Color){48, 155, 68, 255} : (SDL_Color){68, 178, 78, 255};
                    draw_voxel_box(ren, ent->x, gy, 14.0f, 0.84f, 0.84f, 18.0f, leaves);
                    draw_voxel_box(ren, ent->x, gy, 32.0f, 0.58f, 0.58f, 14.0f, shade_color(leaves, 1.12f));
                }
            }
        } else if (l->type == LANE_RIVER) {
            for (int e = 0; e < l->entity_count; e++) {
                Entity *log = &l->entities[e];
                if (!log->active) continue;
                draw_voxel_box(ren, log->x, gy, -1.0f, log->width, 0.76f, 6.0f, (SDL_Color){148, 92, 46, 255});
                draw_voxel_box(ren, log->x, gy, 5.0f, log->width * 0.92f, 0.58f, 2.0f, (SDL_Color){176, 114, 62, 255});
            }
        }

        /* Draw Player on their row so entities in front properly occlude */
        if (l->index == player_row) {
            draw_chicken(ren, player.x, player.y, player.z, player.facing, player.squash, player.alive, player.death_type);
        }

        /* Draw Vehicles & Trains */
        if (l->type == LANE_ROAD) {
            for (int e = 0; e < l->entity_count; e++) {
                Entity *car = &l->entities[e];
                if (!car->active) continue;
                SDL_Color body_c;
                if (car->variant == 0) body_c = (SDL_Color){232, 62, 62, 255};
                else if (car->variant == 1) body_c = (SDL_Color){56, 134, 240, 255};
                else if (car->variant == 2) body_c = (SDL_Color){248, 198, 36, 255};
                else body_c = (SDL_Color){238, 242, 248, 255};

                float h = (car->variant == 3) ? 24.0f : 14.0f;
                draw_voxel_box(ren, car->x, gy, 2.0f, car->width, 0.74f, h, body_c);
                if (car->variant != 3) {
                    /* Cabin roof */
                    draw_voxel_box(ren, car->x, gy, 2.0f + h, car->width * 0.56f, 0.64f, 10.0f, (SDL_Color){235, 245, 255, 255});
                } else {
                    /* Truck cab */
                    float cab_x = car->x + (l->dir > 0 ? car->width * 0.34f : -car->width * 0.34f);
                    draw_voxel_box(ren, cab_x, gy, 2.0f, 0.55f, 0.72f, 20.0f, (SDL_Color){225, 70, 55, 255});
                }
            }
        } else if (l->type == LANE_RAIL && l->train_passing) {
            draw_voxel_box(ren, l->train_x, gy, 4.0f, 13.5f, 0.82f, 28.0f, (SDL_Color){215, 52, 52, 255});
            draw_voxel_box(ren, l->train_x, gy, 32.0f, 13.3f, 0.76f, 4.0f, (SDL_Color){240, 242, 246, 255});
        }
    }

    /* Draw Particles */
    for (int i = 0; i < MAX_PARTICLES; i++) {
        if (particles[i].life > 0.0f) {
            SDL_Color pc = { particles[i].r, particles[i].g, particles[i].b, 255 };
            draw_voxel_box(ren, particles[i].x, particles[i].y, particles[i].z, 0.16f, 0.16f, 6.0f, pc);
        }
    }

    cam_x = orig_cam_x;
    cam_y = orig_cam_y;
}

/* UI Screens */
static void draw_hud(SDL_Renderer *ren) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%d", score);
    draw_text_shadow(ren, buf, 32, 24, 6, (SDL_Color){255, 255, 255, 255});

    snprintf(buf, sizeof(buf), "BEST %d", high_scores[0].score > score ? high_scores[0].score : score);
    draw_text_shadow(ren, buf, 32, 74, 3, (SDL_Color){255, 232, 110, 255});

    snprintf(buf, sizeof(buf), "COINS %d", coins_collected);
    int cw = text_width(buf, 3);
    draw_text_shadow(ren, buf, SCREEN_W - cw - 32, 28, 3, (SDL_Color){255, 215, 55, 255});
}

static void draw_panel(SDL_Renderer *ren, int x, int y, int w, int h) {
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_Rect shadow = { x + 8, y + 8, w, h };
    SDL_SetRenderDrawColor(ren, 10, 15, 25, 180);
    SDL_RenderFillRect(ren, &shadow);

    SDL_Rect box = { x, y, w, h };
    SDL_SetRenderDrawColor(ren, 26, 34, 52, 240);
    SDL_RenderFillRect(ren, &box);

    SDL_SetRenderDrawColor(ren, 255, 215, 65, 255);
    SDL_RenderDrawRect(ren, &box);
    SDL_Rect inner = { x + 3, y + 3, w - 6, h - 6 };
    SDL_RenderDrawRect(ren, &inner);
}

static void draw_title_overlay(SDL_Renderer *ren) {
    int bob_y = (int)(sinf(title_bob) * 8.0f);
    draw_text_centered(ren, "CROSSY BRICK", SCREEN_W / 2, 110 + bob_y, 9, (SDL_Color){255, 255, 255, 255});
    draw_text_centered(ren, "TRIMUI BRICK PRO EDITION", SCREEN_W / 2, 188 + bob_y, 3, (SDL_Color){255, 220, 75, 255});

    draw_panel(ren, SCREEN_W / 2 - 270, 490, 540, 195);
    draw_text_centered(ren, "[A] PLAY GAME", SCREEN_W / 2, 520, 4, (SDL_Color){115, 245, 130, 255});
    draw_text_centered(ren, "[Y] HIGH SCORES (TOP 10)", SCREEN_W / 2, 572, 3, (SDL_Color){255, 225, 95, 255});
    draw_text_centered(ren, "[D-PAD] HOP   [START] PAUSE", SCREEN_W / 2, 616, 3, (SDL_Color){200, 215, 235, 255});
    draw_text_centered(ren, "[B] EXIT TO LAUNCHER", SCREEN_W / 2, 650, 2, (SDL_Color){160, 175, 195, 255});
}

static void draw_pause_overlay(SDL_Renderer *ren) {
    draw_panel(ren, SCREEN_W / 2 - 230, SCREEN_H / 2 - 110, 460, 220);
    draw_text_centered(ren, "PAUSED", SCREEN_W / 2, SCREEN_H / 2 - 75, 6, (SDL_Color){255, 225, 80, 255});
    draw_text_centered(ren, "[A / START] RESUME", SCREEN_W / 2, SCREEN_H / 2 + 5, 3, (SDL_Color){120, 245, 140, 255});
    draw_text_centered(ren, "[B] QUIT TO TITLE", SCREEN_W / 2, SCREEN_H / 2 + 52, 3, (SDL_Color){245, 115, 115, 255});
}

static void draw_gameover_overlay(SDL_Renderer *ren) {
    int pw = 680;
    int ph = 540;
    int px = (SCREEN_W - pw) / 2;
    int py = (SCREEN_H - ph) / 2;
    draw_panel(ren, px, py, pw, ph);

    draw_text_centered(ren, "GAME OVER", SCREEN_W / 2, py + 28, 7, (SDL_Color){255, 85, 85, 255});

    char buf[64];
    snprintf(buf, sizeof(buf), "FINAL SCORE: %d   COINS: %d", score, coins_collected);
    draw_text_centered(ren, buf, SCREEN_W / 2, py + 98, 3, (SDL_Color){255, 255, 255, 255});

    if (is_new_record && !score_processed) {
        draw_text_centered(ren, "NEW TOP 10 HIGH SCORE!", SCREEN_W / 2, py + 142, 4, (SDL_Color){255, 220, 60, 255});
        draw_text_centered(ren, "ENTER YOUR NAME OR SKIP", SCREEN_W / 2, py + 184, 3, (SDL_Color){185, 205, 230, 255});

        /* Draw 6 character slots */
        int slot_w = 56;
        int gap = 14;
        int total_w = NAME_LEN * slot_w + (NAME_LEN - 1) * gap;
        int start_x = (SCREEN_W - total_w) / 2;
        int slot_y = py + 235;

        for (int i = 0; i < NAME_LEN; i++) {
            int sx = start_x + i * (slot_w + gap);
            bool selected = (entry_cursor == i);
            SDL_Rect r = { sx, slot_y, slot_w, 72 };
            SDL_SetRenderDrawColor(ren, selected ? 70 : 38, selected ? 95 : 50, selected ? 140 : 75, 255);
            SDL_RenderFillRect(ren, &r);
            SDL_SetRenderDrawColor(ren, selected ? 255 : 130, selected ? 225 : 150, selected ? 65 : 180, 255);
            SDL_RenderDrawRect(ren, &r);

            if (selected) {
                draw_text_centered(ren, "^", sx + slot_w / 2, slot_y - 24, 3, (SDL_Color){255, 225, 65, 255});
                draw_text_centered(ren, "V", sx + slot_w / 2, slot_y + 78, 3, (SDL_Color){255, 225, 65, 255});
            }

            char ch_str[2] = { entry_name[i], '\0' };
            draw_text_centered(ren, ch_str, sx + slot_w / 2, slot_y + 16, 6, (SDL_Color){255, 255, 255, 255});
        }

        /* SAVE and SKIP action buttons */
        int btn_y = py + 365;
        bool save_sel = (entry_cursor == NAME_LEN);
        bool skip_sel = (entry_cursor == NAME_LEN + 1);

        SDL_Rect save_btn = { SCREEN_W / 2 - 220, btn_y, 190, 54 };
        SDL_SetRenderDrawColor(ren, save_sel ? 55 : 35, save_sel ? 165 : 85, save_sel ? 85 : 50, 255);
        SDL_RenderFillRect(ren, &save_btn);
        SDL_SetRenderDrawColor(ren, save_sel ? 255 : 120, save_sel ? 235 : 180, save_sel ? 90 : 130, 255);
        SDL_RenderDrawRect(ren, &save_btn);
        draw_text_centered(ren, "SAVE", save_btn.x + save_btn.w / 2, btn_y + 14, 4, (SDL_Color){255, 255, 255, 255});

        SDL_Rect skip_btn = { SCREEN_W / 2 + 30, btn_y, 190, 54 };
        SDL_SetRenderDrawColor(ren, skip_sel ? 165 : 85, skip_sel ? 65 : 40, skip_sel ? 65 : 40, 255);
        SDL_RenderFillRect(ren, &skip_btn);
        SDL_SetRenderDrawColor(ren, skip_sel ? 255 : 180, skip_sel ? 235 : 120, skip_sel ? 90 : 120, 255);
        SDL_RenderDrawRect(ren, &skip_btn);
        draw_text_centered(ren, "SKIP", skip_btn.x + skip_btn.w / 2, btn_y + 14, 4, (SDL_Color){255, 255, 255, 255});

        draw_text_centered(ren, "[UP/DN] LETTER   [LT/RT] MOVE   [A] CONFIRM   [B] SKIP", SCREEN_W / 2, py + 455, 2, (SDL_Color){185, 200, 225, 255});
    } else {
        if (last_saved_rank >= 0) {
            snprintf(buf, sizeof(buf), "SAVED AT RANK #%d!", last_saved_rank + 1);
            draw_text_centered(ren, buf, SCREEN_W / 2, py + 150, 4, (SDL_Color){115, 245, 130, 255});
        } else {
            draw_text_centered(ren, "BETTER LUCK NEXT HOP!", SCREEN_W / 2, py + 150, 4, (SDL_Color){190, 210, 235, 255});
        }

        const char *opts[3] = { "PLAY AGAIN", "VIEW TOP 10 SCORES", "TITLE SCREEN" };
        for (int i = 0; i < 3; i++) {
            int oy = py + 230 + i * 68;
            bool sel = (gameover_menu_choice == i);
            SDL_Rect r = { SCREEN_W / 2 - 220, oy, 440, 52 };
            SDL_SetRenderDrawColor(ren, sel ? 65 : 36, sel ? 95 : 46, sel ? 145 : 68, 255);
            SDL_RenderFillRect(ren, &r);
            SDL_SetRenderDrawColor(ren, sel ? 255 : 110, sel ? 220 : 130, sel ? 65 : 160, 255);
            SDL_RenderDrawRect(ren, &r);
            draw_text_centered(ren, opts[i], SCREEN_W / 2, oy + 14, 4, sel ? (SDL_Color){255, 235, 95, 255} : (SDL_Color){220, 225, 235, 255});
        }

        draw_text_centered(ren, "[UP/DN] SELECT   [A] CONFIRM", SCREEN_W / 2, py + 470, 3, (SDL_Color){185, 200, 225, 255});
    }
}

static void draw_highscores_overlay(SDL_Renderer *ren) {
    int pw = 660;
    int ph = 610;
    int px = (SCREEN_W - pw) / 2;
    int py = (SCREEN_H - ph) / 2;
    draw_panel(ren, px, py, pw, ph);

    draw_text_centered(ren, "TOP 10 HIGH SCORES", SCREEN_W / 2, py + 26, 5, (SDL_Color){255, 220, 65, 255});
    draw_text_shadow(ren, "RANK   NAME       SCORE   COINS", px + 75, py + 92, 3, (SDL_Color){155, 185, 225, 255});

    for (int i = 0; i < MAX_HIGHSCORES; i++) {
        int ry = py + 132 + i * 40;
        char line[64];
        snprintf(line, sizeof(line), "#%-2d    %-6s     %-5d   %d",
                 i + 1, high_scores[i].name, high_scores[i].score, high_scores[i].coins);

        SDL_Color row_col = (SDL_Color){230, 235, 245, 255};
        if (i == last_saved_rank) row_col = (SDL_Color){115, 255, 135, 255};
        else if (i == 0) row_col = (SDL_Color){255, 225, 75, 255};
        else if (i == 1) row_col = (SDL_Color){215, 225, 238, 255};
        else if (i == 2) row_col = (SDL_Color){235, 165, 105, 255};

        draw_text_shadow(ren, line, px + 75, ry, 3, row_col);
    }

    draw_text_centered(ren, "[A / B] BACK TO TITLE", SCREEN_W / 2, py + 556, 3, (SDL_Color){255, 220, 85, 255});
}

/* Input Handling (Normalized for Trimui Brick Pro Gamepad + Keyboard) */
typedef enum {
    ACT_NONE = 0,
    ACT_UP,
    ACT_DOWN,
    ACT_LEFT,
    ACT_RIGHT,
    ACT_A,
    ACT_B,
    ACT_Y,
    ACT_START
} InputAction;

static void handle_action(InputAction act, bool *running) {
    if (act == ACT_NONE) return;

    if (state == STATE_TITLE) {
        if (act == ACT_A || act == ACT_START) {
            play_sfx(440.0f, 880.0f, 0.15f, 0.40f, 1);
            reset_game();
            state = STATE_PLAYING;
        } else if (act == ACT_Y) {
            play_sfx(520.0f, 660.0f, 0.10f, 0.30f, 1);
            last_saved_rank = -1;
            state = STATE_HIGHSCORES;
        } else if (act == ACT_B) {
            *running = false;
        }
    } else if (state == STATE_PLAYING) {
        if (act == ACT_UP || act == ACT_A) try_hop(0, 1);
        else if (act == ACT_DOWN) try_hop(0, -1);
        else if (act == ACT_LEFT) try_hop(-1, 0);
        else if (act == ACT_RIGHT) try_hop(1, 0);
        else if (act == ACT_START) {
            state = STATE_PAUSED;
            play_sfx(300.0f, 220.0f, 0.10f, 0.30f, 0);
        }
    } else if (state == STATE_PAUSED) {
        if (act == ACT_A || act == ACT_START) {
            state = STATE_PLAYING;
            play_sfx(220.0f, 340.0f, 0.10f, 0.30f, 0);
        } else if (act == ACT_B) {
            state = STATE_TITLE;
        }
    } else if (state == STATE_GAMEOVER_ENTRY) {
        if (is_new_record && !score_processed) {
            if (act == ACT_LEFT) {
                entry_cursor = (entry_cursor + NAME_LEN + 1) % (NAME_LEN + 2);
                play_sfx(400.0f, 450.0f, 0.05f, 0.25f, 1);
            } else if (act == ACT_RIGHT) {
                entry_cursor = (entry_cursor + 1) % (NAME_LEN + 2);
                play_sfx(400.0f, 450.0f, 0.05f, 0.25f, 1);
            } else if (act == ACT_UP) {
                if (entry_cursor < NAME_LEN) {
                    int idx = (char_to_set_idx(entry_name[entry_cursor]) + 1) % charset_len;
                    entry_name[entry_cursor] = CHARSET[idx];
                    play_sfx(520.0f, 600.0f, 0.05f, 0.25f, 1);
                }
            } else if (act == ACT_DOWN) {
                if (entry_cursor < NAME_LEN) {
                    int idx = (char_to_set_idx(entry_name[entry_cursor]) - 1 + charset_len) % charset_len;
                    entry_name[entry_cursor] = CHARSET[idx];
                    play_sfx(480.0f, 400.0f, 0.05f, 0.25f, 1);
                }
            } else if (act == ACT_A || act == ACT_START) {
                if (entry_cursor < NAME_LEN) {
                    /* Advance cursor to next slot or SAVE button */
                    entry_cursor++;
                    play_sfx(560.0f, 680.0f, 0.06f, 0.25f, 1);
                } else if (entry_cursor == NAME_LEN) {
                    /* SAVE */
                    last_saved_rank = insert_high_score(entry_name, score, coins_collected);
                    score_processed = true;
                    gameover_menu_choice = 0;
                    play_sfx(520.0f, 1040.0f, 0.22f, 0.45f, 1);
                } else {
                    /* SKIP */
                    last_saved_rank = -1;
                    score_processed = true;
                    gameover_menu_choice = 0;
                    play_sfx(300.0f, 200.0f, 0.12f, 0.30f, 0);
                }
            } else if (act == ACT_B) {
                /* Instant SKIP shortcut */
                last_saved_rank = -1;
                score_processed = true;
                gameover_menu_choice = 0;
                play_sfx(300.0f, 200.0f, 0.12f, 0.30f, 0);
            }
        } else {
            if (act == ACT_UP) {
                gameover_menu_choice = (gameover_menu_choice + 2) % 3;
                play_sfx(420.0f, 480.0f, 0.05f, 0.25f, 1);
            } else if (act == ACT_DOWN) {
                gameover_menu_choice = (gameover_menu_choice + 1) % 3;
                play_sfx(420.0f, 380.0f, 0.05f, 0.25f, 1);
            } else if (act == ACT_A || act == ACT_START) {
                if (gameover_menu_choice == 0) {
                    play_sfx(440.0f, 880.0f, 0.15f, 0.40f, 1);
                    reset_game();
                    state = STATE_PLAYING;
                } else if (gameover_menu_choice == 1) {
                    state = STATE_HIGHSCORES;
                } else {
                    reset_game();
                    state = STATE_TITLE;
                }
            } else if (act == ACT_B) {
                reset_game();
                state = STATE_TITLE;
            }
        }
    } else if (state == STATE_HIGHSCORES) {
        if (act == ACT_A || act == ACT_B || act == ACT_START) {
            play_sfx(420.0f, 320.0f, 0.08f, 0.25f, 1);
            reset_game();
            state = STATE_TITLE;
        }
    }
}

int main(int argc, char *argv[]) {
    (void)argc;
    (void)argv;
    srand((unsigned int)time(NULL));

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK) < 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    SDL_Window *win = SDL_CreateWindow("Crossy Brick - Trimui Brick Pro",
                                       SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       SCREEN_W, SCREEN_H, SDL_WINDOW_SHOWN);
    if (!win) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) {
        ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    }
    SDL_RenderSetLogicalSize(ren, SCREEN_W, SCREEN_H);
    SDL_ShowCursor(SDL_DISABLE);

    /* Open GameController / Joystick */
    SDL_GameController *pad = NULL;
    SDL_Joystick *joy = NULL;
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        if (SDL_IsGameController(i)) {
            pad = SDL_GameControllerOpen(i);
            break;
        } else if (!joy) {
            joy = SDL_JoystickOpen(i);
        }
    }

    /* Init Procedural Audio */
    SDL_AudioSpec want, have;
    memset(&want, 0, sizeof(want));
    want.freq = SAMPLE_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 1;
    want.samples = 512;
    want.callback = audio_callback;
    audio_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (audio_dev) {
        SDL_PauseAudioDevice(audio_dev, 0);
    }

    load_high_scores();
    reset_game();
    state = STATE_TITLE;

    bool running = true;
    Uint64 prev_ticks = SDL_GetPerformanceCounter();
    double freq = (double)SDL_GetPerformanceFrequency();
    bool axis_x_centered = true;
    bool axis_y_centered = true;

    while (running) {
        Uint64 now = SDL_GetPerformanceCounter();
        float dt = (float)((now - prev_ticks) / freq);
        prev_ticks = now;
        if (dt > 0.05f) dt = 0.05f;

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                running = false;
            } else if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                InputAction act = ACT_NONE;
                switch (ev.key.keysym.sym) {
                    case SDLK_UP:
                    case SDLK_w:      act = ACT_UP; break;
                    case SDLK_DOWN:
                    case SDLK_s:      act = ACT_DOWN; break;
                    case SDLK_LEFT:
                    case SDLK_a:      act = ACT_LEFT; break;
                    case SDLK_RIGHT:
                    case SDLK_d:      act = ACT_RIGHT; break;
                    case SDLK_RETURN:
                    case SDLK_SPACE:
                    case SDLK_z:      act = ACT_A; break;
                    case SDLK_ESCAPE:
                    case SDLK_BACKSPACE:
                    case SDLK_x:      act = ACT_B; break;
                    case SDLK_y:
                    case SDLK_TAB:    act = ACT_Y; break;
                    case SDLK_p:      act = ACT_START; break;
                    default: break;
                }
                handle_action(act, &running);
            } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                InputAction act = ACT_NONE;
                switch (ev.cbutton.button) {
                    case SDL_CONTROLLER_BUTTON_DPAD_UP:    act = ACT_UP; break;
                    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:  act = ACT_DOWN; break;
                    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:  act = ACT_LEFT; break;
                    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: act = ACT_RIGHT; break;
                    /* Note: On Nintendo/Trimui layout, east/south buttons may map to A/B */
                    case SDL_CONTROLLER_BUTTON_A:
                    case SDL_CONTROLLER_BUTTON_B:          act = (ev.cbutton.button == SDL_CONTROLLER_BUTTON_B) ? ACT_A : ACT_B; break;
                    case SDL_CONTROLLER_BUTTON_X:
                    case SDL_CONTROLLER_BUTTON_Y:          act = ACT_Y; break;
                    case SDL_CONTROLLER_BUTTON_START:
                    case SDL_CONTROLLER_BUTTON_GUIDE:      act = ACT_START; break;
                    default: break;
                }
                handle_action(act, &running);
            } else if (ev.type == SDL_CONTROLLERAXISMOTION) {
                if (ev.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX) {
                    if (ev.caxis.value < -16000 && axis_x_centered) {
                        axis_x_centered = false;
                        handle_action(ACT_LEFT, &running);
                    } else if (ev.caxis.value > 16000 && axis_x_centered) {
                        axis_x_centered = false;
                        handle_action(ACT_RIGHT, &running);
                    } else if (abs(ev.caxis.value) < 8000) {
                        axis_x_centered = true;
                    }
                } else if (ev.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) {
                    if (ev.caxis.value < -16000 && axis_y_centered) {
                        axis_y_centered = false;
                        handle_action(ACT_UP, &running);
                    } else if (ev.caxis.value > 16000 && axis_y_centered) {
                        axis_y_centered = false;
                        handle_action(ACT_DOWN, &running);
                    } else if (abs(ev.caxis.value) < 8000) {
                        axis_y_centered = true;
                    }
                }
            } else if (!pad && ev.type == SDL_JOYHATMOTION) {
                if (ev.jhat.value & SDL_HAT_UP) handle_action(ACT_UP, &running);
                else if (ev.jhat.value & SDL_HAT_DOWN) handle_action(ACT_DOWN, &running);
                else if (ev.jhat.value & SDL_HAT_LEFT) handle_action(ACT_LEFT, &running);
                else if (ev.jhat.value & SDL_HAT_RIGHT) handle_action(ACT_RIGHT, &running);
            } else if (!pad && ev.type == SDL_JOYBUTTONDOWN) {
                InputAction act = ACT_NONE;
                if (ev.jbutton.button == 0) act = ACT_A;
                else if (ev.jbutton.button == 1) act = ACT_B;
                else if (ev.jbutton.button == 2 || ev.jbutton.button == 3) act = ACT_Y;
                else if (ev.jbutton.button == 7 || ev.jbutton.button == 9) act = ACT_START;
                handle_action(act, &running);
            }
        }

        update_game(dt);

        draw_world(ren);
        if (state == STATE_PLAYING) {
            draw_hud(ren);
        } else if (state == STATE_TITLE) {
            draw_title_overlay(ren);
        } else if (state == STATE_PAUSED) {
            draw_hud(ren);
            draw_pause_overlay(ren);
        } else if (state == STATE_GAMEOVER_ENTRY) {
            draw_gameover_overlay(ren);
        } else if (state == STATE_HIGHSCORES) {
            draw_highscores_overlay(ren);
        }

        SDL_RenderPresent(ren);
    }

    if (audio_dev) SDL_CloseAudioDevice(audio_dev);
    if (pad) SDL_GameControllerClose(pad);
    if (joy) SDL_JoystickClose(joy);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
