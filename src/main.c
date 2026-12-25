#include <SDL.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define CHIP8_MEM_SIZE   4096
#define CHIP8_NUM_REGS   16
#define CHIP8_STACK_SIZE 16
#define CHIP8_KEY_COUNT  16
#define CHIP8_WIDTH      64
#define CHIP8_HEIGHT     32
#define CHIP8_START_ADDR 0x200
#define CHIP8_FONT_ADDR  0x050

#define SCALE            12
#define CYCLES_PER_FRAME 10

typedef struct {
    uint16_t opcode;
    uint8_t  memory[CHIP8_MEM_SIZE];
    uint8_t  V[CHIP8_NUM_REGS];
    uint16_t I;
    uint16_t pc;
    uint8_t  gfx[CHIP8_WIDTH * CHIP8_HEIGHT];
    uint8_t  delay_timer;
    uint8_t  sound_timer;
    uint16_t stack[CHIP8_STACK_SIZE];
    uint16_t sp;
    uint8_t  key[CHIP8_KEY_COUNT];
    bool     draw_flag;
} Chip8;

static const uint8_t CHIP8_FONTSET[80] = {
    0xF0, 0x90, 0x90, 0x90, 0xF0, // 0
    0x20, 0x60, 0x20, 0x20, 0x70, // 1
    0xF0, 0x10, 0xF0, 0x80, 0xF0, // 2
    0xF0, 0x10, 0xF0, 0x10, 0xF0, // 3
    0x90, 0x90, 0xF0, 0x10, 0x10, // 4
    0xF0, 0x80, 0xF0, 0x10, 0xF0, // 5
    0xF0, 0x80, 0xF0, 0x90, 0xF0, // 6
    0xF0, 0x10, 0x20, 0x40, 0x40, // 7
    0xF0, 0x90, 0xF0, 0x90, 0xF0, // 8
    0xF0, 0x90, 0xF0, 0x10, 0xF0, // 9
    0xF0, 0x90, 0xF0, 0x90, 0x90, // A
    0xE0, 0x90, 0xE0, 0x90, 0xE0, // B
    0xF0, 0x80, 0x80, 0x80, 0xF0, // C
    0xE0, 0x90, 0x90, 0x90, 0xE0, // D
    0xF0, 0x80, 0xF0, 0x80, 0x80, // E
    0xF0, 0x80, 0xF0, 0x80, 0x80  // F
};

static void chip8_init(Chip8 *chip8) {
    memset(chip8, 0, sizeof(*chip8));
    chip8->pc = CHIP8_START_ADDR;
    memcpy(&chip8->memory[CHIP8_FONT_ADDR], CHIP8_FONTSET, sizeof(CHIP8_FONTSET));
}

static bool chip8_load_rom(Chip8 *chip8, const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        perror("fopen");
        return false;
    }

    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return false;
    }
    long size = ftell(fp);
    rewind(fp);

    if (size <= 0 || size > (long)(CHIP8_MEM_SIZE - CHIP8_START_ADDR)) {
        fprintf(stderr, "Invalid ROM size: %ld bytes\n", size);
        fclose(fp);
        return false;
    }

    size_t read_bytes = fread(&chip8->memory[CHIP8_START_ADDR], 1, (size_t)size, fp);
    fclose(fp);
    return read_bytes == (size_t)size;
}

static void op_cls(Chip8 *chip8) {
    memset(chip8->gfx, 0, sizeof(chip8->gfx));
    chip8->draw_flag = true;
}

static void op_ret(Chip8 *chip8) {
    if (chip8->sp == 0) return;
    chip8->sp--;
    chip8->pc = chip8->stack[chip8->sp];
}

static void op_drw(Chip8 *chip8, uint8_t x, uint8_t y, uint8_t n) {
    uint16_t px = chip8->V[x] % CHIP8_WIDTH;
    uint16_t py = chip8->V[y] % CHIP8_HEIGHT;

    chip8->V[0xF] = 0;
    for (uint8_t yline = 0; yline < n; yline++) {
        if (py + yline >= CHIP8_HEIGHT) break;

        uint8_t pixel = chip8->memory[chip8->I + yline];
        for (uint8_t xline = 0; xline < 8; xline++) {
            if (px + xline >= CHIP8_WIDTH) break;

            if ((pixel & (0x80u >> xline)) != 0) {
                size_t idx = (size_t)(px + xline) + (size_t)(py + yline) * CHIP8_WIDTH;
                if (chip8->gfx[idx] == 1) {
                    chip8->V[0xF] = 1;
                }
                chip8->gfx[idx] ^= 1;
            }
        }
    }
    chip8->draw_flag = true;
}

static void chip8_cycle(Chip8 *chip8) {
    chip8->opcode = (uint16_t)((chip8->memory[chip8->pc] << 8) | chip8->memory[chip8->pc + 1]);

    uint16_t nnn = chip8->opcode & 0x0FFFu;
    uint8_t  x   = (chip8->opcode & 0x0F00u) >> 8;
    uint8_t  y   = (chip8->opcode & 0x00F0u) >> 4;
    uint8_t  kk  = chip8->opcode & 0x00FFu;
    uint8_t  n   = chip8->opcode & 0x000Fu;

    bool advance_pc = true;

    switch (chip8->opcode & 0xF000u) {
        case 0x0000u:
            switch (chip8->opcode & 0x00FFu) {
                case 0x00E0u: op_cls(chip8); break;
                case 0x00EEu: op_ret(chip8); break;
                default: break;
            }
            break;
        case 0x1000u: // JP addr
            chip8->pc = nnn;
            advance_pc = false;
            break;
        case 0x2000u: // CALL addr
            if (chip8->sp < CHIP8_STACK_SIZE) {
                chip8->stack[chip8->sp++] = chip8->pc + 2;
                chip8->pc = nnn;
                advance_pc = false;
            }
            break;
        case 0x6000u: // LD Vx, byte
            chip8->V[x] = kk;
            break;
        case 0x7000u: // ADD Vx, byte
            chip8->V[x] = (uint8_t)(chip8->V[x] + kk);
            break;
        case 0xA000u: // LD I, addr
            chip8->I = nnn;
            break;
        case 0xD000u: // DRW Vx, Vy, nibble
            op_drw(chip8, x, y, n);
            break;
        default:
            break;
    }

    if (advance_pc) {
        chip8->pc += 2;
    }
}

static void chip8_tick_timers(Chip8 *chip8) {
    if (chip8->delay_timer > 0) chip8->delay_timer--;
    if (chip8->sound_timer > 0) chip8->sound_timer--;
}

static void render_chip8(SDL_Renderer *renderer, SDL_Texture *texture, Chip8 *chip8) {
    uint32_t pixels[CHIP8_WIDTH * CHIP8_HEIGHT];
    for (int i = 0; i < CHIP8_WIDTH * CHIP8_HEIGHT; i++) {
        pixels[i] = chip8->gfx[i] ? 0xFF00FF00u : 0xFF000000u;
    }

    SDL_UpdateTexture(texture, NULL, pixels, CHIP8_WIDTH * (int)sizeof(uint32_t));
    SDL_RenderClear(renderer);
    SDL_RenderCopy(renderer, texture, NULL, NULL);
    SDL_RenderPresent(renderer);
    chip8->draw_flag = false;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <rom_path>\n", argv[0]);
        return 1;
    }

    Chip8 chip8;
    chip8_init(&chip8);
    if (!chip8_load_rom(&chip8, argv[1])) {
        return 1;
    }

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    SDL_Window *window = SDL_CreateWindow(
        "CHIP-8",
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        CHIP8_WIDTH * SCALE,
        CHIP8_HEIGHT * SCALE,
        SDL_WINDOW_SHOWN
    );
    SDL_Renderer *renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
    SDL_Texture *texture = SDL_CreateTexture(
        renderer,
        SDL_PIXELFORMAT_ARGB8888,
        SDL_TEXTUREACCESS_STREAMING,
        CHIP8_WIDTH,
        CHIP8_HEIGHT
    );

    bool running = true;
    const uint32_t frame_delay_ms = 1000 / 60;

    while (running) {
        uint32_t frame_start = SDL_GetTicks();

        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) {
                running = false;
            }
        }

        for (int i = 0; i < CYCLES_PER_FRAME; i++) {
            chip8_cycle(&chip8);
        }

        chip8_tick_timers(&chip8);

        if (chip8.draw_flag) {
            render_chip8(renderer, texture, &chip8);
        }

        uint32_t elapsed = SDL_GetTicks() - frame_start;
        if (elapsed < frame_delay_ms) {
            SDL_Delay(frame_delay_ms - elapsed);
        }
    }

    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
