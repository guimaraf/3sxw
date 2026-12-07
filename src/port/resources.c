#include "port/resources.h"
#include "port/uwp_diagnostics.h"
#include "port/paths.h"
#include "port/utils.h"
#include "utils/sha256.h"

#include <SDL3/SDL.h>
#if !defined(SF3_UWP)
#include "port/single_instance.h"

#include <cdio/iso9660.h>
#include <stdio.h>
#include <string.h>
#endif

#define EXPECTED_AFS_SHA "f9fa50f3a124ec9fa9465aa9c8546c2d867887eb39f711a070762a0324ba5604"
#define ERROR_LEN_MAX 512

static const char* afs_path = NULL;

#if CHECKSUM || !defined(SF3_UWP)
static bool resource_checksum_matches(const char* path) {
    SDL_IOStream* io = SDL_IOFromFile(path, "rb");
    if (io == NULL) {
        return false;
    }

    sha256 sha;
    if (!sha256_init(&sha)) {
        SDL_CloseIO(io);
        return false;
    }

    uint8_t buffer[16 * 1024];
    size_t bytes_read;
    while ((bytes_read = SDL_ReadIO(io, buffer, sizeof(buffer))) != 0) {
        if (!sha256_append(&sha, buffer, bytes_read)) {
            break;
        }
    }

    const bool reached_end = SDL_GetIOStatus(io) == SDL_IO_STATUS_EOF;
    const bool closed = SDL_CloseIO(io);
    char hex[SHA256_HEX_SIZE];
    const bool hashed = sha256_finalize_hex(&sha, hex);
    return bytes_read == 0 && reached_end && closed && hashed && SDL_strcmp(hex, EXPECTED_AFS_SHA) == 0;
}
#endif

#if defined(SF3_UWP)
static void copy_sdl_error(char* destination, size_t destination_size) {
    const char* error = SDL_GetError();
    SDL_strlcpy(destination, error != NULL && error[0] != '\0' ? error : "(none)", destination_size);
}

static void write_uwp_resource_check_log(const char* path,
                                         bool path_info_ok,
                                         const SDL_PathInfo* path_info,
                                         const char* path_info_error,
                                         bool stream_opened,
                                         const char* stream_open_error,
                                         Sint64 stream_size,
                                         const char* stream_size_error,
                                         size_t sample_bytes_read,
                                         const char* sample_hex,
                                         SDL_IOStatus stream_status,
                                         const char* stream_read_error,
                                         bool stream_closed,
                                         const char* stream_close_error,
                                         bool file_detected) {
    if (!SF3_UWP_DIAGNOSTIC_DISK_LOGGING) return;
    const char* base_path = Paths_GetPrefPath();
    const char* data_path = Paths_GetDataPath();
    char* log_path = NULL;

    if (data_path != NULL) {
        SDL_asprintf(&log_path, "%suwp_resource_check.log", data_path);
    } else if (base_path != NULL) {
        SDL_asprintf(&log_path, "%suwp_resource_check.log", base_path);
    }

    if (log_path == NULL) {
        SDL_Log("UWP resource diagnostic: couldn't allocate the log path.");
        return;
    }

    char* report = NULL;
    const int report_length = SDL_asprintf(
        &report,
        "3SXW UWP resource diagnostic\n"
        "build_date=%s\n"
        "build_time=%s\n"
        "base_path=%s\n"
        "data_path=%s\n"
        "afs_path=%s\n"
        "path_info_success=%d\n"
        "path_info_type=%d\n"
        "path_info_size=%llu\n"
        "path_info_error=%s\n"
        "file_detected=%d\n"
        "stream_opened=%d\n"
        "stream_open_error=%s\n"
        "stream_size=%lld\n"
        "stream_size_error=%s\n"
        "sample_bytes_read=%llu\n"
        "sample_hex=%s\n"
        "stream_status=%d\n"
        "stream_read_error=%s\n"
        "stream_closed=%d\n"
        "stream_close_error=%s\n",
        __DATE__,
        __TIME__,
        base_path != NULL ? base_path : "(null)",
        data_path != NULL ? data_path : "(null)",
        path != NULL ? path : "(null)",
        path_info_ok ? 1 : 0,
        (int)path_info->type,
        (unsigned long long)path_info->size,
        path_info_error,
        file_detected ? 1 : 0,
        stream_opened ? 1 : 0,
        stream_open_error,
        (long long)stream_size,
        stream_size_error,
        (unsigned long long)sample_bytes_read,
        sample_hex,
        (int)stream_status,
        stream_read_error,
        stream_closed ? 1 : 0,
        stream_close_error);

    if (report == NULL || report_length < 0) {
        SDL_Log("UWP resource diagnostic: couldn't format the report: %s", SDL_GetError());
        SDL_free(report);
        SDL_free(log_path);
        return;
    }

    SDL_ClearError();
    SDL_IOStream* log_stream = SDL_IOFromFile(log_path, "wb");
    if (log_stream == NULL) {
        SDL_Log("UWP resource diagnostic: couldn't open %s: %s", log_path, SDL_GetError());
    } else {
        const size_t report_size = (size_t)report_length;
        const size_t report_written = SDL_WriteIO(log_stream, report, report_size);
        const bool log_closed = SDL_CloseIO(log_stream);
        if (report_written != report_size || !log_closed) {
            SDL_Log("UWP resource diagnostic: couldn't write the complete report to %s: %s",
                    log_path,
                    SDL_GetError());
        }
    }

    SDL_free(report);
    SDL_free(log_path);
}
#endif

static bool file_exists(const char* path) {
    SDL_PathInfo path_info = { 0 };
#if defined(SF3_UWP)
    SDL_ClearError();
#endif
    const bool path_info_ok = SDL_GetPathInfo(path, &path_info);
    const bool detected = path_info_ok && path_info.type == SDL_PATHTYPE_FILE;

#if defined(SF3_UWP)
    char path_info_error[256];
    copy_sdl_error(path_info_error, sizeof(path_info_error));

    SDL_ClearError();
    SDL_IOStream* stream = SDL_IOFromFile(path, "rb");
    const bool stream_opened = stream != NULL;
    char stream_open_error[256];
    copy_sdl_error(stream_open_error, sizeof(stream_open_error));

    Sint64 stream_size = -1;
    char stream_size_error[256] = "(not attempted)";
    size_t sample_bytes_read = 0;
    char sample_hex[33] = "";
    SDL_IOStatus stream_status = SDL_IO_STATUS_READY;
    char stream_read_error[256] = "(not attempted)";
    bool stream_closed = false;
    char stream_close_error[256] = "(not attempted)";

    if (stream != NULL) {
        SDL_ClearError();
        stream_size = SDL_GetIOSize(stream);
        copy_sdl_error(stream_size_error, sizeof(stream_size_error));

        unsigned char sample[16] = { 0 };
        SDL_ClearError();
        sample_bytes_read = SDL_ReadIO(stream, sample, sizeof(sample));
        stream_status = SDL_GetIOStatus(stream);
        copy_sdl_error(stream_read_error, sizeof(stream_read_error));

        for (size_t i = 0; i < sample_bytes_read; i++) {
            SDL_snprintf(&sample_hex[i * 2], sizeof(sample_hex) - (i * 2), "%02X", sample[i]);
        }

        SDL_ClearError();
        stream_closed = SDL_CloseIO(stream);
        copy_sdl_error(stream_close_error, sizeof(stream_close_error));
    }

    write_uwp_resource_check_log(path,
                                 path_info_ok,
                                 &path_info,
                                 path_info_error,
                                 stream_opened,
                                 stream_open_error,
                                 stream_size,
                                 stream_size_error,
                                 sample_bytes_read,
                                 sample_hex,
                                 stream_status,
                                 stream_read_error,
                                 stream_closed,
                                 stream_close_error,
                                 detected);
#endif

    return detected;
}

#if !defined(SF3_UWP)
#define CHUNK_SECTORS 16
#define BUFFER_SIZE (ISO_BLOCKSIZE * CHUNK_SECTORS)

typedef enum FlowState { INIT, DIALOG_OPENED, COPY_ERROR, COPY_FATAL_ERROR, COPY_SUCCESS, COPY_CANCELED } ResourceCopyingFlowState;
typedef enum DialogResult { DIALOG_RESULT_NONE, DIALOG_RESULT_SELECTED, DIALOG_RESULT_CANCELED, DIALOG_RESULT_ERROR } DialogResult;
typedef enum ResourceCopyResult { RESOURCE_COPIED, RESOURCE_INVALID_MEDIA, RESOURCE_COPY_ERROR } ResourceCopyResult;

static ResourceCopyingFlowState flow_state = INIT;
static SDL_Window* dialog_owner_window = NULL;
static char error[ERROR_LEN_MAX] = { 0 };
static SDL_Mutex* dialog_result_mutex = NULL;
static DialogResult dialog_result = DIALOG_RESULT_NONE;
static char* selected_iso_path = NULL;
static char dialog_error[ERROR_LEN_MAX] = { 0 };
static bool dialog_callback_pending = false;
static bool shutdown_requested = false;
static const SDL_DialogFileFilter iso_dialog_filter = { .name = "Game ISO", .pattern = "iso" };

static void create_dialog_parent_window() {
    if (dialog_owner_window != NULL) {
        return;
    }

    dialog_owner_window = SDL_CreateWindow("3SX", 1, 1, SDL_WINDOW_HIDDEN);

    if (dialog_owner_window == NULL) {
        return;
    }

    SDL_ShowWindow(dialog_owner_window);
    SDL_RaiseWindow(dialog_owner_window);
}

static void destroy_dialog_owner_window() {
    if (dialog_owner_window == NULL) {
        return;
    }

    SDL_DestroyWindow(dialog_owner_window);
    dialog_owner_window = NULL;
}

static bool create_resources_directory() {
    char* path = Resources_GetPath(NULL);
    const bool created = path != NULL && SDL_CreateDirectory(path);

    if (!created) {
        SDL_snprintf(error,
                     ERROR_LEN_MAX,
                     "Failed to create the resources directory:\n%s\n\n%s",
                     path != NULL ? path : "<unavailable>",
                     SDL_GetError());
    }

    SDL_free(path);
    return created;
}

static void open_file_dialog_callback(void* userdata, const char* const* filelist, int filter) {
    (void)userdata;
    (void)filter;

    DialogResult result = DIALOG_RESULT_SELECTED;
    char* iso_path = NULL;
    char callback_error[ERROR_LEN_MAX] = { 0 };

    if (filelist == NULL) {
        result = DIALOG_RESULT_ERROR;
        SDL_snprintf(callback_error, sizeof(callback_error), "The ISO selection dialog failed:\n\n%s", SDL_GetError());
    } else if (filelist[0] == NULL) {
        result = DIALOG_RESULT_CANCELED;
    } else {
        iso_path = SDL_strdup(filelist[0]);

        if (iso_path == NULL) {
            result = DIALOG_RESULT_ERROR;
            SDL_snprintf(callback_error, sizeof(callback_error), "Couldn't store the selected ISO path:\n\n%s", SDL_GetError());
        }
    }

    if (dialog_result_mutex == NULL) {
        SDL_free(iso_path);
        return;
    }

    SDL_LockMutex(dialog_result_mutex);
    dialog_callback_pending = false;

    if (shutdown_requested) {
        SDL_UnlockMutex(dialog_result_mutex);
        SDL_free(iso_path);
        return;
    }

    SDL_free(selected_iso_path);
    selected_iso_path = iso_path;
    dialog_result = result;
    SDL_strlcpy(dialog_error, callback_error, sizeof(dialog_error));
    SDL_UnlockMutex(dialog_result_mutex);
}

static ResourceCopyResult extract_iso_resource(const char* iso_path, const char* output, bool unattended) {
    iso9660_t* iso = iso9660_open(iso_path);

    if (iso == NULL) {
        SDL_snprintf(error, ERROR_LEN_MAX, "Failed to open the selected ISO:\n%s", iso_path);
        return RESOURCE_INVALID_MEDIA;
    }

    iso9660_stat_t* stat = iso9660_ifs_stat(iso, "/THIRD/SF33RD.AFS;1");

    if (stat == NULL) {
        stat = iso9660_ifs_stat(iso, "/SF33RD.AFS;1");
    }
    if (stat == NULL || stat->type != _STAT_FILE || stat->total_size == 0) {
        if (stat != NULL) {
            iso9660_stat_free(stat);
        }
        iso9660_close(iso);
        SDL_snprintf(error,
                     ERROR_LEN_MAX,
                     "A readable SF33RD.AFS was not found in the selected ISO.\n%s",
                     iso_path);
        return RESOURCE_INVALID_MEDIA;
    }

    SDL_IOStream* dst_io = SDL_IOFromFile(output, "wb");

    if (dst_io == NULL) {
        iso9660_stat_free(stat);
        iso9660_close(iso);
        SDL_snprintf(error, ERROR_LEN_MAX, "Failed to create the resource file:\n%s\n\n%s", output, SDL_GetError());
        return RESOURCE_COPY_ERROR;
    }

    uint8_t buffer[BUFFER_SIZE];
    uint64_t bytes_remaining = stat->total_size;
    lsn_t current_lsn = stat->lsn;
    ResourceCopyResult result = RESOURCE_COPIED;
    int last_progress = 0;
#if CHECKSUM
    const bool verify_checksum = true;
#else
    const bool verify_checksum = unattended;
#endif
    sha256 sha;
    if (verify_checksum && !sha256_init(&sha)) {
        SDL_CloseIO(dst_io);
        iso9660_stat_free(stat);
        iso9660_close(iso);
        SDL_snprintf(error, ERROR_LEN_MAX, "Couldn't initialize verification for SF33RD.AFS.");
        return RESOURCE_COPY_ERROR;
    }

    while (bytes_remaining > 0) {
        const size_t bytes_to_read = (size_t)SDL_min(sizeof(buffer), bytes_remaining);
        const uint64_t sectors_to_read = (bytes_to_read + ISO_BLOCKSIZE - 1) / ISO_BLOCKSIZE;
        const long bytes_read = iso9660_iso_seek_read(iso, buffer, current_lsn, sectors_to_read);

        if (bytes_read < (long)bytes_to_read || bytes_read > (long)sizeof(buffer)) {
            SDL_snprintf(error,
                         ERROR_LEN_MAX,
                         "Failed to read game resources from ISO:\n%s\n\nExpected %zu bytes, received %ld.",
                         iso_path,
                         bytes_to_read,
                         bytes_read);
            result = RESOURCE_INVALID_MEDIA;
            break;
        }

        const size_t bytes_written = SDL_WriteIO(dst_io, buffer, bytes_to_read);

        if (bytes_written != bytes_to_read) {
            SDL_snprintf(error,
                         ERROR_LEN_MAX,
                         "Failed to write the complete resource file:\n%s\n\n%s",
                         output,
                         SDL_GetError());
            result = RESOURCE_COPY_ERROR;
            break;
        }

        if (verify_checksum && !sha256_append(&sha, buffer, bytes_to_read)) {
            SDL_snprintf(error, ERROR_LEN_MAX, "Couldn't calculate the SF33RD.AFS checksum.");
            result = RESOURCE_COPY_ERROR;
            break;
        }

        bytes_remaining -= bytes_to_read;
        current_lsn += sectors_to_read;

        const int progress = (int)(10 * (stat->total_size - bytes_remaining) / stat->total_size);
        if (unattended && progress > last_progress && progress < 10) {
            printf("progress 0.%d Extracting SF33RD.AFS\n", progress);
            fflush(stdout);
            last_progress = progress;
        }
    }

    iso9660_stat_free(stat);
    iso9660_close(iso);

    if (!SDL_CloseIO(dst_io) && result == RESOURCE_COPIED) {
        SDL_snprintf(error, ERROR_LEN_MAX, "Failed to finish writing the resource file:\n%s\n\n%s", output, SDL_GetError());
        result = RESOURCE_COPY_ERROR;
    }

    if (verify_checksum) {
        char hex[SHA256_HEX_SIZE];
        const bool hashed = sha256_finalize_hex(&sha, hex);
        if (result == RESOURCE_COPIED) {
            if (!hashed) {
                SDL_snprintf(error, ERROR_LEN_MAX, "Couldn't calculate the SF33RD.AFS checksum.");
                result = RESOURCE_COPY_ERROR;
            } else if (SDL_strcmp(hex, EXPECTED_AFS_SHA) != 0) {
                SDL_snprintf(error, ERROR_LEN_MAX, "SF33RD.AFS does not match the version supported by 3SXW.");
                result = RESOURCE_INVALID_MEDIA;
            }
        }
    }

    return result;
}

static ResourceCopyResult copy_afs_resource(const char* source, const char* output) {
    if (!file_exists(source)) {
        SDL_snprintf(error, ERROR_LEN_MAX, "Select a readable SF33RD.AFS file.");
        return RESOURCE_INVALID_MEDIA;
    }
    if (!SDL_CopyFile(source, output)) {
        SDL_snprintf(error, ERROR_LEN_MAX, "Failed to copy SF33RD.AFS.\n%s", SDL_GetError());
        return RESOURCE_COPY_ERROR;
    }
    if (!resource_checksum_matches(output)) {
        SDL_snprintf(error, ERROR_LEN_MAX, "SF33RD.AFS does not match the version supported by 3SXW.");
        return RESOURCE_INVALID_MEDIA;
    }
    return RESOURCE_COPIED;
}

static ResourceCopyResult install_resources(const char* media_path, bool unattended) {
    const char* extension = strrchr(media_path, '.');
    const bool is_afs = unattended && extension != NULL && SDL_strcasecmp(extension, ".afs") == 0;
    if (unattended && !is_afs && (extension == NULL || SDL_strcasecmp(extension, ".iso") != 0)) {
        SDL_snprintf(error, ERROR_LEN_MAX, "Select a compatible .iso or .afs file.");
        return RESOURCE_INVALID_MEDIA;
    }

    if (!create_resources_directory()) {
        return RESOURCE_COPY_ERROR;
    }

    const char* dst_path = Resources_GetAFSPath();
    char* temporary_path = NULL;
    if (dst_path == NULL || SDL_asprintf(&temporary_path, "%s.setup-tmp", dst_path) < 0 || temporary_path == NULL) {
        SDL_snprintf(error, ERROR_LEN_MAX, "Couldn't allocate the resource output path.");
        return RESOURCE_COPY_ERROR;
    }

    // The game lock excludes other writers. A retry replaces a partial copy.
    ResourceCopyResult result = is_afs ? copy_afs_resource(media_path, temporary_path)
                                      : extract_iso_resource(media_path, temporary_path, unattended);
    if (result == RESOURCE_COPIED && !SDL_RenamePath(temporary_path, dst_path)) {
        SDL_snprintf(error, ERROR_LEN_MAX, "Failed to install SF33RD.AFS:\n%s\n\n%s", dst_path, SDL_GetError());
        result = RESOURCE_COPY_ERROR;
    }

    if (result != RESOURCE_COPIED) {
        SDL_RemovePath(temporary_path);
    }
    SDL_free(temporary_path);
    return result;
}

int Resources_Prepare(const char* media_path) {
    const SingleInstanceResult lock = SingleInstance_Acquire(error, sizeof(error));
    if (lock != SINGLE_INSTANCE_ACQUIRED) {
        fprintf(stderr,
                "%s\n",
                lock == SINGLE_INSTANCE_ALREADY_RUNNING ? "Close the running 3SXW instance and retry setup." : error);
        return 1;
    }

    puts("progress 0 Checking existing game resources");
    fflush(stdout);
    const char* path = Resources_GetAFSPath();
    ResourceCopyResult result = RESOURCE_COPY_ERROR;
    if (path != NULL && resource_checksum_matches(path)) {
        puts("progress 1 Already built");
        result = RESOURCE_COPIED;
    } else if (media_path == NULL || *media_path == '\0') {
        fputs("wrong-input game Select a compatible PlayStation 2 ISO or an extracted SF33RD.AFS.\n", stderr);
    } else {
        result = install_resources(media_path, true);
        if (result == RESOURCE_COPIED) {
            puts("progress 1 Game resources ready");
        } else if (result == RESOURCE_INVALID_MEDIA) {
            fprintf(stderr, "wrong-input game %.*s\n", (int)strcspn(error, "\r\n"), error);
        } else {
            fprintf(stderr, "%s\n", error);
        }
    }

    SingleInstance_Release();
    return result == RESOURCE_COPIED ? 0 : 1;
}

static void open_dialog() {
    if (dialog_result_mutex == NULL) {
        dialog_result_mutex = SDL_CreateMutex();

        if (dialog_result_mutex == NULL) {
            SDL_snprintf(error, ERROR_LEN_MAX, "Failed to initialize the ISO selection dialog:\n\n%s", SDL_GetError());
            flow_state = COPY_FATAL_ERROR;
            return;
        }
    }

    SDL_LockMutex(dialog_result_mutex);
    SDL_free(selected_iso_path);
    selected_iso_path = NULL;
    dialog_result = DIALOG_RESULT_NONE;
    dialog_error[0] = '\0';
    dialog_callback_pending = true;
    shutdown_requested = false;
    SDL_UnlockMutex(dialog_result_mutex);

    flow_state = DIALOG_OPENED;
    SDL_ShowOpenFileDialog(
        open_file_dialog_callback, NULL, dialog_owner_window, &iso_dialog_filter, 1, NULL, false);
}

static void process_dialog_result() {
    DialogResult result = DIALOG_RESULT_NONE;
    char* iso_path = NULL;
    char result_error[ERROR_LEN_MAX] = { 0 };

    SDL_LockMutex(dialog_result_mutex);
    result = dialog_result;

    if (result != DIALOG_RESULT_NONE) {
        iso_path = selected_iso_path;
        selected_iso_path = NULL;
        dialog_result = DIALOG_RESULT_NONE;
        SDL_strlcpy(result_error, dialog_error, sizeof(result_error));
        dialog_error[0] = '\0';
    }

    SDL_UnlockMutex(dialog_result_mutex);

    switch (result) {
    case DIALOG_RESULT_NONE:
        break;

    case DIALOG_RESULT_SELECTED:
        flow_state = install_resources(iso_path, false) == RESOURCE_COPIED ? COPY_SUCCESS : COPY_ERROR;
        break;

    case DIALOG_RESULT_CANCELED:
        flow_state = COPY_CANCELED;
        break;

    case DIALOG_RESULT_ERROR:
        SDL_strlcpy(error, result_error, sizeof(error));
        flow_state = COPY_FATAL_ERROR;
        break;
    }

    SDL_free(iso_path);
}
#endif

char* Resources_GetPath(const char* file_path) {
    char* full_path = NULL;

#if defined(SF3_UWP)
    const char* base = Paths_GetBasePath();
    if (base == NULL) {
        return NULL;
    }

    // Keep the UWP resource file in the app-created LocalState/data directory.
    if (Paths_GetDataPath() == NULL) {
        return NULL;
    }

    // SDL's WinRT pref path can end with repeated separators when org and app are empty.
    // Trim them before adding the LocalState-relative data path.
    size_t base_length = SDL_strlen(base);
    while (base_length > 0 && (base[base_length - 1] == '\\' || base[base_length - 1] == '/')) {
        base_length--;
    }

    if (file_path == NULL) {
        SDL_asprintf(&full_path, "%.*s\\data\\", (int)base_length, base);
    } else {
        SDL_asprintf(&full_path, "%.*s\\data\\%s", (int)base_length, base, file_path);
    }
#else
    const char* base = Paths_GetPrefPath();
    if (base == NULL) {
        return NULL;
    }
    if (file_path == NULL) {
        SDL_asprintf(&full_path, "%sresources/", base);
    } else {
        SDL_asprintf(&full_path, "%sresources/%s", base, file_path);
    }
#endif

    return full_path;
}

bool Resources_Check() {
    const char* afs_path = Resources_GetAFSPath();
    const bool afs_present = afs_path != NULL && file_exists(afs_path);

    if (!afs_present) {
        return false;
    }

#if CHECKSUM
    return resource_checksum_matches(afs_path);
#else
    return true;
#endif
}

ResourcesFlowResult Resources_RunResourceCopyingFlow() {
#if defined(SF3_UWP)
    char missing_message[ERROR_LEN_MAX];
    SDL_snprintf(missing_message,
                 sizeof(missing_message),
                 "The required SF33RD.AFS file is missing:\n%s\n\nTransfer your legally obtained file to this LocalState location with Xbox Device Portal. The game will now close.",
                 Resources_GetAFSPath());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Missing game resource", missing_message, NULL);
    return RESOURCES_FLOW_EXIT_REQUESTED;
#else
    switch (flow_state) {
    case INIT:
        create_dialog_parent_window();
        const char* required_path = Resources_GetAFSPath();
        char* missing_message = NULL;
        SDL_asprintf(&missing_message,
                     "3SX requires the following game resource file:\n\n%s\n\nPlace the correctly named file at this path, or choose a valid Street Fighter III: 3rd Strike ISO in the next dialog.",
                     required_path);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION,
                                 "Required game resource is missing",
                                 missing_message != NULL ? missing_message : required_path,
                                 dialog_owner_window);
        SDL_free(missing_message);
        open_dialog();
        break;

    case DIALOG_OPENED:
        process_dialog_result();
        break;

    case COPY_ERROR:
        log_error("Resource copy failed: %s", error);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Error", error, dialog_owner_window);
        open_dialog();
        break;

    case COPY_FATAL_ERROR:
        char fatal_message[ERROR_LEN_MAX + 128];
        log_error("Fatal resource selection error: %s", error);
        SDL_snprintf(fatal_message, sizeof(fatal_message), "%s\n\nThe game will now close.", error);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Resource error", fatal_message, dialog_owner_window);
        Resources_Quit();
        flow_state = INIT;
        return RESOURCES_FLOW_EXIT_REQUESTED;

    case COPY_CANCELED:
        char canceled_message[ERROR_LEN_MAX];
        SDL_snprintf(canceled_message,
                     sizeof(canceled_message),
                     "The required SF33RD.AFS file was not selected:\n%s\n\nThe game will now close.",
                     Resources_GetAFSPath());
        SDL_ShowSimpleMessageBox(
            SDL_MESSAGEBOX_INFORMATION, "Resource selection canceled", canceled_message, dialog_owner_window);
        Resources_Quit();
        flow_state = INIT;
        return RESOURCES_FLOW_EXIT_REQUESTED;

    case COPY_SUCCESS:
        char* resources_path = Resources_GetPath(NULL);
        char* message = NULL;
        SDL_asprintf(&message, "You can find them at:\n%s", resources_path);
        SDL_ShowSimpleMessageBox(
            SDL_MESSAGEBOX_INFORMATION, "Resources copied successfully", message, dialog_owner_window);
        SDL_free(resources_path);
        SDL_free(message);
        Resources_Quit();
        flow_state = INIT;
        return RESOURCES_FLOW_READY;
    }

    return RESOURCES_FLOW_IN_PROGRESS;
#endif
}

void Resources_Quit() {
#if !defined(SF3_UWP)
    bool callback_pending = false;

    if (dialog_result_mutex != NULL) {
        SDL_LockMutex(dialog_result_mutex);
        shutdown_requested = true;
        callback_pending = dialog_callback_pending;
        SDL_free(selected_iso_path);
        selected_iso_path = NULL;
        dialog_result = DIALOG_RESULT_NONE;
        dialog_error[0] = '\0';
        SDL_UnlockMutex(dialog_result_mutex);

        if (!callback_pending) {
            SDL_DestroyMutex(dialog_result_mutex);
            dialog_result_mutex = NULL;
        }
    }

    if (!callback_pending) {
        destroy_dialog_owner_window();
    }
#endif
}

const char* Resources_GetAFSPath() {
    if (afs_path == NULL) {
        afs_path = Resources_GetPath("SF33RD.AFS");
    }

    return afs_path;
}
