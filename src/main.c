#include "main.h"
#include "args.h"
#include "common.h"
#include "configuration.h"
#include "port/debug/debug_log.h"
#include "port/sdl/sdl_app.h"
#include "port/sdl/sdl_game_renderer.h"
#include "sf33rd/AcrSDK/common/mlPAD.h"
#include "sf33rd/AcrSDK/ps2/flps2debug.h"
#include "sf33rd/AcrSDK/ps2/flps2etc.h"
#include "sf33rd/AcrSDK/ps2/flps2render.h"
#include "sf33rd/AcrSDK/ps2/foundaps2.h"
#include "sf33rd/Source/Common/MemMan.h"
#include "sf33rd/Source/Common/PPGFile.h"
#include "sf33rd/Source/Common/PPGWork.h"
#include "sf33rd/Source/Compress/zlibApp.h"
#include "sf33rd/Source/Game/debug/Debug.h"
#include "sf33rd/Source/Game/effect/effect.h"
#include "sf33rd/Source/Game/engine/plcnt.h"
#include "sf33rd/Source/Game/engine/workuser.h"
#include "sf33rd/Source/Game/init3rd.h"
#include "sf33rd/Source/Game/io/gd3rd.h"
#include "sf33rd/Source/Game/io/ioconv.h"
#include "sf33rd/Source/Game/menu/menu.h"
#include "sf33rd/Source/Game/rendering/color3rd.h"
#include "sf33rd/Source/Game/rendering/dc_ghost.h"
#include "sf33rd/Source/Game/rendering/mtrans.h"
#include "sf33rd/Source/Game/rendering/texcash.h"
#include "sf33rd/Source/Game/sound/sound3rd.h"
#include "sf33rd/Source/Game/stage/bg.h"
#include "sf33rd/Source/Game/system/ramcnt.h"
#include "sf33rd/Source/Game/system/pause.h"
#include "sf33rd/Source/Game/system/sys_sub.h"
#include "sf33rd/Source/Game/system/sys_sub2.h"
#include "sf33rd/Source/Game/system/work_sys.h"
#include "sf33rd/Source/PS2/mc/knjsub.h"
#include "sf33rd/Source/PS2/mc/mcsub.h"
#include "structs.h"
#include "test/test_runner.h"

#if DEBUG
#include "sf33rd/Source/Game/debug/debug_config.h"
#endif

#include "port/io/afs.h"
#include "port/paths.h"
#include "port/resources.h"
#include "port/single_instance.h"
#include "port/utils.h"

#include <SDL3/SDL.h>
#if defined(_WIN32) && !defined(SF3_UWP)
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>
#endif

#if _WIN32 && DEBUG
// Including windows.h causes conflicts with the Polygon struct, so I just included the header where
// AllocConsole is and the Windows-specific typedefs that it requires.
#include <windef.h>

#include <ConsoleApi.h>
#endif

#include <memory.h>
#include <stdbool.h>
#include <stdio.h>

typedef enum MainPhase {
    MAIN_PHASE_INIT,
    MAIN_PHASE_COPYING_RESOURCES,
    MAIN_PHASE_INITIALIZED,
} MainPhase;

s32 system_init_level;
MPP mpp_w;
Configuration configuration = { 0 };

static u8 dctex_linear_mem[0x800];
static u8 texcash_melt_buffer_mem[0x1000];
static u8 tpu_free_mem[0x2000];
static MainPhase phase = MAIN_PHASE_INIT;
static int main_argc = 0;
static char* main_command_line = NULL;
static DebugTaskStats* debug_current_task_stats = NULL;
static bool afs_initialized = false;
static bool game_initialized = false;
static bool sdl_full_initialized = false;

static u8* mppMalloc(u32 size) {
    return flAllocMemory(size);
}

// Initialization

static void cpInitTask() {
    memset(&task, 0, sizeof(task));
}

static void njUserInit() {
    s32 i;
    u32 size;

    sysFF = 1;
    mpp_w.sysStop = false;
    mpp_w.inGame = false;
    mpp_w.language = 0;
    mmSystemInitialize();
    flGetFrame(&mpp_w.fmsFrame);
    seqsInitialize(mppMalloc(seqsGetUseMemorySize()));
    ppg_Initialize(mppMalloc(0x60000), 0x60000);
    zlib_Initialize(mppMalloc(0x10000), 0x10000);
    size = flGetSpace();
    mpp_w.ramcntBuff = mppMalloc(size);
    Init_ram_control_work(mpp_w.ramcntBuff, size);

    for (i = 0; i < 0x14; i++) {
        mpp_w.useChar[i] = 0;
    }

    Interrupt_Timer = 0;
    Disp_Size_H = 100;
    Disp_Size_V = 100;
    Country = 4;

    if (Country == 0) {
        while (1) {}
    }

    Init_sound_system();
    Init_bgm_work();
    sndInitialLoad();
    cpInitTask();
    cpReadyTask(TASK_INIT, Init_Task);
}

static void distributeScratchPadAddress() {
    dctex_linear = (s16*)dctex_linear_mem;
    texcash_melt_buffer = (u8*)texcash_melt_buffer_mem;
    tpu_free = (TexturePoolUsed*)tpu_free_mem;
}

static void sf3_init() {
#if DEBUG
    DebugConfig_Init();
#endif

    flInitialize();
    flSetRenderState(FLRENDER_BACKCOLOR, 0);
    system_init_level = 0;
    ppgWorkInitializeApprication();
    distributeScratchPadAddress();
    njdp2d_init();
    njUserInit();
    palCreateGhost();
    ppgMakeConvTableTexDC();
    appSetupBasePriority();
    MemcardInit();
}

#if _WIN32 && DEBUG
static void init_windows_console() {
    // attaches to an existing console for printouts. Works with windows CMD but not MSYS2
    if (AttachConsole(ATTACH_PARENT_PROCESS) == 0) {
        // if fails, then allocate a new console
        AllocConsole();
    }
    freopen("CONIN$", "r", stdin);
    freopen("CONOUT$", "w", stdout);
    freopen("CONOUT$", "w", stderr);
}
#endif

static bool initialize_game() {
    if (!SDLApp_FullInit()) {
        return false;
    }

    sdl_full_initialized = true;
    SDLApp_WriteDebugSessionInfo();

#if _WIN32 && DEBUG
    init_windows_console();
#endif

    const char* afs_path = Resources_GetAFSPath();

    if (!AFS_Init(afs_path)) {
        critical_error("Couldn't initialize the required game resource file:\n%s\n\nSDL error: %s",
                       afs_path,
                       SDL_GetError());
        return false;
    }

    afs_initialized = true;
    sf3_init();
    game_initialized = true;
    return true;
}

static void cleanup() {
    if (game_initialized || system_init_level != 0) {
        Exit_sound_system();
        game_initialized = false;
    }

    if (afs_initialized) {
        AFS_Finish();
        afs_initialized = false;
    }

    if (sdl_full_initialized) {
        SDLGameRenderer_WriteDebugTextureHandleStats();
        sdl_full_initialized = false;
    }

    DebugLog_Shutdown();
    SDL_free(main_command_line);
    main_command_line = NULL;
    Resources_Quit();
    SDLApp_Quit();
    SingleInstance_Release();
    Paths_Quit();
}

// Iteration

static void cpLoopTask() {
#if DEBUG
    disp_ramcnt_free_area();

    if (sysSLOW) {
        if (--Slow_Timer == 0) {
            sysSLOW = 0;
            Game_pause &= 0x7F;
        } else {
            Game_pause |= 0x80;
        }
    }
#endif

    for (int i = 0; i < 11; i++) {
        struct _TASK* task_ptr = &task[i];
        Uint64 task_start_ns = 0;

        if (debug_current_task_stats != NULL) {
            debug_current_task_stats->condition[i] = task_ptr->condition;
            debug_current_task_stats->r_no[i][0] = task_ptr->r_no[0];
            debug_current_task_stats->r_no[i][1] = task_ptr->r_no[1];
            debug_current_task_stats->r_no[i][2] = task_ptr->r_no[2];
            debug_current_task_stats->r_no[i][3] = task_ptr->r_no[3];
        }

        switch (task_ptr->condition) {
        case 1:
            if (debug_current_task_stats != NULL) {
                task_start_ns = SDL_GetTicksNS();
            }

            task_ptr->func_adrs(task_ptr);

            if (debug_current_task_stats != NULL) {
                debug_current_task_stats->task_ms[i] = (double)(SDL_GetTicksNS() - task_start_ns) / 1e6;
            }

            break;

        case 2:
            task_ptr->condition = 1;
            break;

        case 3:
            break;
        }
    }
}

static void appCopyKeyData() {
    // FIXME: Should PLsw be saved/restored too?
    PLsw[0][1] = PLsw[0][0];
    PLsw[1][1] = PLsw[1][0];
    PLsw[0][0] = p1sw_buff;
    PLsw[1][0] = p2sw_buff;
}

static void appClearKeyData() {
    p1sw_buff = 0;
    p2sw_buff = 0;
    p3sw_buff = 0;
    p4sw_buff = 0;
    p1sw_0 = 0;
    p1sw_1 = 0;
    p2sw_0 = 0;
    p2sw_1 = 0;
    p3sw_0 = 0;
    p3sw_1 = 0;
    p4sw_0 = 0;
    p4sw_1 = 0;
    SDL_zeroa(PLsw);
}

static void handle_platform_pause_request() {
    const bool explicit_pause_request = SDLApp_ConsumePauseRequest();

    if (!explicit_pause_request && SDLApp_HasInputFocus()) {
        return;
    }

    appClearKeyData();
    Pause_RequestFromPlatformEvent();
}

void njUserMain() {
    CPU_Time_Lag[0] = 0;
    CPU_Time_Lag[1] = 0;
    CPU_Rec[0] = 0;
    CPU_Rec[1] = 0;

    Check_Replay_Status(0, Replay_Status[0]);
    Check_Replay_Status(1, Replay_Status[1]);

    cpLoopTask();

    if ((Game_pause != 0x81) && (Mode_Type == MODE_VERSUS) && (Play_Mode == 1)) {
        if ((plw[0].wu.operator == 0) && (CPU_Rec[0] == 0) && (Replay_Status[0] == 1)) {
            p1sw_0 = 0;

            Check_Replay_Status(0, 1);

            if (Debug_w[0x21]) {
                flPrintColor(0xFFFFFFFF);
                flPrintL(0x10, 0xA, "FAKE REC! PL1");
            }
        }

        if ((plw[1].wu.operator == 0) && (CPU_Rec[1] == 0) && (Replay_Status[1] == 1)) {
            p2sw_0 = 0;

            Check_Replay_Status(1, 1);

            if (Debug_w[0x21]) {
                flPrintColor(0xFFFFFFFF);
                flPrintL(0x10, 0xA, "FAKE REC!     PL2");
            }
        }
    }
}

#if DEBUG
static void configure_slow_timer() {
    if (test_flag) {
        return;
    }

    if (mpp_w.sysStop) {
        sysSLOW = 1;

        switch (io_w.data[1].sw_new) {
        case SWK_LEFT_STICK:
            mpp_w.sysStop = false;
            // fallthrough

        case SWK_LEFT_SHOULDER:
            Slow_Timer = 1;
            break;

        default:
            switch (io_w.data[1].sw & (SWK_LEFT_SHOULDER | SWK_LEFT_TRIGGER)) {
            case SWK_LEFT_SHOULDER | SWK_LEFT_TRIGGER:
                if ((sysFF = Debug_w[1]) == 0) {
                    sysFF = 1;
                }

                sysSLOW = 1;
                Slow_Timer = 1;

                break;

            case SWK_LEFT_TRIGGER:
                if (Slow_Timer == 0) {
                    if ((Slow_Timer = Debug_w[0]) == 0) {
                        Slow_Timer = 1;
                    }

                    sysFF = 1;
                }

                break;

            default:
                Slow_Timer = 2;
                break;
            }

            break;
        }
    } else if (io_w.data[1].sw_new & SWK_LEFT_STICK) {
        mpp_w.sysStop = true;
    }
}
#endif

static Uint64 debug_timing_start(const DebugStepStats* stats) {
    return stats != NULL ? SDL_GetTicksNS() : 0;
}

static double debug_timing_elapsed(Uint64 start_ns) {
    return (double)(SDL_GetTicksNS() - start_ns) / 1e6;
}

static void game_step_0(DebugStepStats* step_stats, DebugTaskStats* task_stats) {
    Uint64 step_start_ns = debug_timing_start(step_stats);
    AFS_RunServer();
    if (step_stats != NULL) {
        step_stats->afs_run_server_ms = debug_timing_elapsed(step_start_ns);
    }

    flSetRenderState(FLRENDER_BACKCOLOR, 0xFF000000);

#if DEBUG
    if (Debug_w[0x43]) {
        flSetRenderState(FLRENDER_BACKCOLOR, 0xFF0000FF);
    }
#endif

    step_start_ns = debug_timing_start(step_stats);
    appSetupTempPriority();
    if (step_stats != NULL) {
        step_stats->setup_temp_priority_ms = debug_timing_elapsed(step_start_ns);
    }

    step_start_ns = debug_timing_start(step_stats);
    flPADGetALL();
    if (step_stats != NULL) {
        step_stats->pad_get_all_ms = debug_timing_elapsed(step_start_ns);
    }

    step_start_ns = debug_timing_start(step_stats);
    keyConvert();
    if (step_stats != NULL) {
        step_stats->key_convert_ms = debug_timing_elapsed(step_start_ns);
    }

#if DEBUG
    step_start_ns = debug_timing_start(step_stats);
    if (configuration.test.enabled) {
        TestRunner_Prologue();
    }

    configure_slow_timer();
    if (step_stats != NULL) {
        step_stats->test_prologue_ms = debug_timing_elapsed(step_start_ns);
    }
#endif

    step_start_ns = debug_timing_start(step_stats);
    if ((Play_Mode != 3 && Play_Mode != 1) || (Game_pause != 0x81)) {
        p1sw_1 = p1sw_0;
        p2sw_1 = p2sw_0;
        p3sw_1 = p3sw_0;
        p4sw_1 = p4sw_0;
        p1sw_0 = p1sw_buff;
        p2sw_0 = p2sw_buff;
        p3sw_0 = p3sw_buff;
        p4sw_0 = p4sw_buff;

        if ((task[TASK_MENU].condition == 1) && (Mode_Type == MODE_PARRY_TRAINING) && (Play_Mode == 1)) {
            const u16 sw_buff = p2sw_0;
            p2sw_0 = p1sw_0;
            p1sw_0 = sw_buff;
        }
    }

    appCopyKeyData();
    DebugLog_RecordInputState(0, io_w.data[0].sw, PLsw[0][0]);
    DebugLog_RecordInputState(1, io_w.data[1].sw, PLsw[1][0]);
    if (step_stats != NULL) {
        step_stats->input_copy_ms = debug_timing_elapsed(step_start_ns);
    }

    mpp_w.inGame = false;

    const Uint64 game_main_start_ns = debug_timing_start(step_stats);

    step_start_ns = debug_timing_start(step_stats);
    DebugTaskStats* previous_task_stats = debug_current_task_stats;
    debug_current_task_stats = task_stats;
    njUserMain();
    debug_current_task_stats = previous_task_stats;
    if (step_stats != NULL) {
        step_stats->nj_user_main_ms = debug_timing_elapsed(step_start_ns);
    }

    step_start_ns = debug_timing_start(step_stats);
    seqsBeforeProcess();
    if (step_stats != NULL) {
        step_stats->seqs_before_process_ms = debug_timing_elapsed(step_start_ns);
    }

    step_start_ns = debug_timing_start(step_stats);
    njdp2d_draw();
    if (step_stats != NULL) {
        step_stats->njdp2d_draw_ms = debug_timing_elapsed(step_start_ns);
    }

    step_start_ns = debug_timing_start(step_stats);
    seqsAfterProcess();
    if (step_stats != NULL) {
        step_stats->seqs_after_process_ms = debug_timing_elapsed(step_start_ns);
    }

    if (step_stats != NULL) {
        step_stats->game_main_ms = debug_timing_elapsed(game_main_start_ns);
    }

    step_start_ns = debug_timing_start(step_stats);
    KnjFlush();
    if (step_stats != NULL) {
        step_stats->knj_flush_ms = debug_timing_elapsed(step_start_ns);
    }

    step_start_ns = debug_timing_start(step_stats);
    disp_effect_work();
    if (step_stats != NULL) {
        step_stats->disp_effect_work_ms = debug_timing_elapsed(step_start_ns);
    }

    step_start_ns = debug_timing_start(step_stats);
    flFlip(0);
    if (step_stats != NULL) {
        step_stats->fl_flip_ms = debug_timing_elapsed(step_start_ns);
    }
}

static void game_step_1(DebugStepStats* step_stats) {
    Interrupt_Timer += 1;
    Record_Timer += 1;

    Uint64 step_start_ns = debug_timing_start(step_stats);
    Scrn_Renew();
    if (step_stats != NULL) {
        step_stats->scrn_renew_ms = debug_timing_elapsed(step_start_ns);
    }

    step_start_ns = debug_timing_start(step_stats);
    Irl_Family();
    if (step_stats != NULL) {
        step_stats->irl_family_ms = debug_timing_elapsed(step_start_ns);
    }

    step_start_ns = debug_timing_start(step_stats);
    Irl_Scrn();
    if (step_stats != NULL) {
        step_stats->irl_scrn_ms = debug_timing_elapsed(step_start_ns);
    }

    step_start_ns = debug_timing_start(step_stats);
    BGM_Server();
    if (step_stats != NULL) {
        step_stats->bgm_server_ms = debug_timing_elapsed(step_start_ns);
    }

#if DEBUG
    if (configuration.test.enabled) {
        TestRunner_Epilogue();
    }
#endif
}

static bool sdl_poll_helper() {
    SDL_Event event;
    bool continue_running = true;

    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT) {
            continue_running = false;
        }
    }

    return continue_running;
}

static double elapsed_ms(Uint64 start_ns, Uint64 end_ns) {
    return (double)(end_ns - start_ns) / 1e6;
}

static int loop() {
    bool is_running = true;
    int exit_code = 0;
    Uint64 debug_frame = 0;

    while (is_running) {
        switch (phase) {
        case MAIN_PHASE_INIT: {
            if (!SDLApp_PreInit()) {
                exit_code = 1;
                is_running = false;
                break;
            }

            char instance_error[512] = { 0 };
            const SingleInstanceResult instance_result =
                SingleInstance_Acquire(instance_error, sizeof(instance_error));

            if (instance_result == SINGLE_INSTANCE_ALREADY_RUNNING) {
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,
                                         "3SX - Already running",
                                         "3SX is already running.\n\n"
                                         "Close the existing instance before starting the game again.",
                                         NULL);
                is_running = false;
                break;
            }

            if (instance_result == SINGLE_INSTANCE_ERROR) {
                critical_error("Couldn't establish the single-instance lock.\n\n%s", instance_error);
                exit_code = 1;
                is_running = false;
                break;
            }

            char storage_error[1024] = { 0 };

            if (!Paths_ValidatePortableStorage(storage_error, sizeof(storage_error))) {
                critical_error("Portable storage validation failed.\n\n%s\n\nMove or extract the game to a writable folder and try again.",
                               storage_error);
                exit_code = 1;
                is_running = false;
                break;
            }
            SDLGameRenderer_SetDebugIndexedTexturePathEnabled(configuration.debug_runtime.enabled &&
                                                              configuration.debug_runtime.indexed_texture_path_enabled);
            DebugLog_Init(configuration.debug_runtime.enabled,
                          configuration.debug_runtime.light_profile_enabled,
                          main_argc,
                          main_command_line);
            DebugLog_PrintSession("debug_indexed_texture_path=%d\n",
                                  configuration.debug_runtime.indexed_texture_path_enabled);
            DebugLog_PrintSession("debug_light_profile=%d\n", configuration.debug_runtime.light_profile_enabled);
            if (Resources_Check()) {
                if (initialize_game()) {
                    phase = MAIN_PHASE_INITIALIZED;
                } else {
                    exit_code = 1;
                    is_running = false;
                }
            } else {
                phase = MAIN_PHASE_COPYING_RESOURCES;
            }

            break;
        }

        case MAIN_PHASE_COPYING_RESOURCES:
            is_running = sdl_poll_helper();

            if (!is_running) {
                break;
            }

            SDL_Delay(16);

            const ResourcesFlowResult resource_result = Resources_RunResourceCopyingFlow();

            if (resource_result == RESOURCES_FLOW_READY) {
                if (initialize_game()) {
                    phase = MAIN_PHASE_INITIALIZED;
                } else {
                    exit_code = 1;
                    is_running = false;
                }
            } else if (resource_result == RESOURCES_FLOW_EXIT_REQUESTED) {
                is_running = false;
            }

            break;

        case MAIN_PHASE_INITIALIZED:
#if !defined(SF3_UWP)
            if (!DebugLog_IsEnabled()) {
                is_running = SDLApp_PollEvents();

                if (!is_running) {
                    break;
                }

                handle_platform_pause_request();

                SDLApp_BeginFrame();
                game_step_0(NULL, NULL);
                SDLApp_EndFrame(NULL);
                game_step_1(NULL);
                break;
            }
#endif

            const Uint64 frame_start_ns = SDL_GetTicksNS();

            const Uint64 poll_start_ns = frame_start_ns;
            is_running = SDLApp_PollEvents();
            const Uint64 poll_end_ns = SDL_GetTicksNS();

            if (!is_running) {
                break;
            }

            handle_platform_pause_request();

            const Uint64 begin_start_ns = poll_end_ns;
            SDLApp_BeginFrame();
            const Uint64 begin_end_ns = SDL_GetTicksNS();

            const Uint64 game0_start_ns = begin_end_ns;
            DebugStepStats step_stats = { .frame = debug_frame };
            DebugTaskStats task_stats = { .frame = debug_frame };
            DebugLog_BeginFrame(debug_frame);

            game_step_0(&step_stats, &task_stats);
            const Uint64 game0_end_ns = SDL_GetTicksNS();

            SDLAppFrameTiming app_frame_timing = { 0 };
            const Uint64 end_start_ns = game0_end_ns;
            SDLApp_EndFrame(&app_frame_timing);
            const Uint64 end_end_ns = SDL_GetTicksNS();

            const Uint64 game1_start_ns = end_end_ns;
            game_step_1(&step_stats);
            const Uint64 frame_end_ns = SDL_GetTicksNS();

            double end_ms = elapsed_ms(end_start_ns, end_end_ns) - app_frame_timing.sleep_ms;

            if (end_ms < 0.0) {
                end_ms = 0.0;
            }

            const double total_ms = elapsed_ms(frame_start_ns, frame_end_ns);
            DebugFrameTiming frame_timing = {
                .frame = debug_frame,
                .total_ms = total_ms,
                .poll_ms = elapsed_ms(poll_start_ns, poll_end_ns),
                .begin_ms = elapsed_ms(begin_start_ns, begin_end_ns),
                .game0_ms = elapsed_ms(game0_start_ns, game0_end_ns),
                .end_ms = end_ms,
                .game1_ms = elapsed_ms(game1_start_ns, frame_end_ns),
                .sleep_ms = app_frame_timing.sleep_ms,
                .late_flag = total_ms > ((1000.0 / SDLApp_GetTargetFrameRate()) + 1.0) ? 1 : 0,
            };

            DebugLog_RecordFrameTiming(&frame_timing);
            DebugLog_RecordStepStats(&step_stats);
            DebugLog_RecordTaskStats(&task_stats);
#if defined(SF3_UWP)
            SDLApp_RecordUWPGameTiming(&frame_timing, &step_stats, &task_stats);
#endif

            DebugRenderStats render_stats = {
                .frame = debug_frame,
                .render_tasks = app_frame_timing.render_stats.render_tasks,
                .geometry_calls = app_frame_timing.render_stats.geometry_calls,
                .texture_cache_misses = app_frame_timing.render_stats.texture_cache_misses,
                .texture_cache_misses_first_use = app_frame_timing.render_stats.texture_cache_misses_first_use,
                .texture_cache_misses_after_palette_unlock =
                    app_frame_timing.render_stats.texture_cache_misses_after_palette_unlock,
                .texture_cache_misses_after_texture_unlock =
                    app_frame_timing.render_stats.texture_cache_misses_after_texture_unlock,
                .texture_cache_misses_after_release = app_frame_timing.render_stats.texture_cache_misses_after_release,
                .texture_cache_misses_unknown = app_frame_timing.render_stats.texture_cache_misses_unknown,
                .palette_unlocks = app_frame_timing.render_stats.palette_unlocks,
                .texture_unlocks = app_frame_timing.render_stats.texture_unlocks,
                .palette_cache_invalidated_textures =
                    app_frame_timing.render_stats.palette_cache_invalidated_textures,
                .texture_cache_invalidated_textures =
                    app_frame_timing.render_stats.texture_cache_invalidated_textures,
                .release_cache_invalidated_textures =
                    app_frame_timing.render_stats.release_cache_invalidated_textures,
                .indexed_texture_updates = app_frame_timing.render_stats.indexed_texture_updates,
                .indexed_texture_update_pixels = app_frame_timing.render_stats.indexed_texture_update_pixels,
                .indexed_texture_update_ms = app_frame_timing.render_stats.indexed_texture_update_ms,
                .indexed_palette_updates = app_frame_timing.render_stats.indexed_palette_updates,
                .indexed_palette_update_ms = app_frame_timing.render_stats.indexed_palette_update_ms,
                .indexed_texture_rgba_fallbacks = app_frame_timing.render_stats.indexed_texture_rgba_fallbacks,
                .render_sort_ms = app_frame_timing.render_stats.render_sort_ms,
                .render_geometry_ms = app_frame_timing.render_stats.render_geometry_ms,
                .adx_process_ms = app_frame_timing.adx_process_ms,
                .game_renderer_render_ms = app_frame_timing.game_renderer_render_ms,
                .screenshot_ms = app_frame_timing.screenshot_ms,
                .screen_copy_ms = app_frame_timing.screen_copy_ms,
                .debug_text_ms = app_frame_timing.debug_text_ms,
                .present_ms = app_frame_timing.present_ms,
                .cleanup_ms = app_frame_timing.cleanup_ms,
                .cursor_ms = app_frame_timing.cursor_ms,
                .pacing_ms = app_frame_timing.pacing_ms,
                .pacing_overhead_ms = app_frame_timing.pacing_overhead_ms,
                .sleep_overrun_ms = app_frame_timing.sleep_overrun_ms,
            };

            DebugLog_RecordRenderStats(&render_stats);
            debug_frame += 1;
            break;
        }
    }

    cleanup();
    return exit_code;
}

static int run_game(int argc, const char* argv[]) {
    main_argc = argc;

    for (int i = 0; i < argc; i++) {
        char* next_command_line = NULL;
        SDL_asprintf(&next_command_line,
                     "%s%s%s",
                     main_command_line == NULL ? "" : main_command_line,
                     i == 0 ? "" : " ",
                     argv[i] != NULL ? argv[i] : "");
        SDL_free(main_command_line);
        main_command_line = next_command_line;
    }

    read_args(argc, argv, &configuration);
#if !defined(SF3_UWP)
    if (configuration.prepare_resources) {
        return Resources_Prepare(configuration.game_media);
    }

    if (configuration.game_media != NULL) {
        fputs("Use --game-media with --prepare-resources.\n", stderr);
        return 1;
    }
#endif

    return loop();
}

#if defined(_WIN32) && !defined(SF3_UWP)
static int SDLCALL run_game_utf8(int argc, char* argv[]) {
    return run_game(argc, (const char**)argv);
}

int main(void) {
    // SDL reads the Windows command line as UTF-16 and passes UTF-8 paths to the game.
    return SDL_RunApp(0, NULL, run_game_utf8, NULL);
}
#else
int main(int argc, const char* argv[]) {
    return run_game(argc, argv);
}
#endif

s32 mppGetFavoritePlayerNumber() {
    s32 i;
    s32 max = 1;
    s32 num = 0;

#if DEBUG
    if (Debug_w[0x2D]) {
        return Debug_w[0x2D] - 1;
    }
#endif

    for (i = 0; i < 0x14; i++) {
        if (max <= mpp_w.useChar[i]) {
            max = mpp_w.useChar[i];
            num = i + 1;
        }
    }

    return num;
}

// Tasks

void cpReadyTask(TaskID num, void* func_adrs) {
    struct _TASK* task_ptr = &task[num];

    memset(task_ptr, 0, sizeof(struct _TASK));

    task_ptr->func_adrs = func_adrs;
    task_ptr->condition = 2;
}

void cpExitTask(TaskID num) {
    SDL_zero(task[num]);
}
