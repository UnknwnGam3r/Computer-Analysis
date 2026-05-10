#include <curl/curl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#define DEFAULT_ENDPOINT "http://127.0.0.1:8080/av-test"
#define DEFAULT_PAYLOAD_PATH "av_test_dummy_payload.txt"
#define DEFAULT_BEACON_COUNT 3
#define DEFAULT_DELAY_SECONDS 5

static void sleep_seconds(unsigned int seconds) {
#ifdef _WIN32
    Sleep(seconds * 1000U);
#else
    sleep(seconds);
#endif
}

static int has_loopback_host(const char *url, const char *scheme, const char *host) {
    size_t scheme_len = strlen(scheme);
    size_t host_len = strlen(host);

    if (strncmp(url, scheme, scheme_len) != 0) {
        return 0;
    }

    const char *url_host = url + scheme_len;
    if (strncmp(url_host, host, host_len) != 0) {
        return 0;
    }

    char delimiter = url_host[host_len];
    return delimiter == '\0' || delimiter == ':' || delimiter == '/';
}

static int is_loopback_endpoint(const char *url) {
    return has_loopback_host(url, "http://", "127.0.0.1") ||
           has_loopback_host(url, "http://", "localhost") ||
           has_loopback_host(url, "https://", "127.0.0.1") ||
           has_loopback_host(url, "https://", "localhost");
}

static int write_dummy_payload(const char *path) {
    FILE *file = fopen(path, "w");
    if (!file) {
        perror("Failed to create dummy payload file");
        return 1;
    }

    fprintf(file,
            "SIMULATED_AV_TEST_PAYLOAD\n"
            "This file contains synthetic data only.\n"
            "No keystrokes, credentials, user documents, or system secrets are collected.\n"
            "Synthetic activity marker: SIMULATED_KEYLOG_ACTIVITY\n"
            "Synthetic network marker: SIMULATED_EXFILTRATION_TEST\n"
            "Dummy sample: alpha bravo charlie 12345 !@#$%%\n");

    fclose(file);
    return 0;
}

static char *read_file(const char *path) {
    FILE *file = fopen(path, "rb");
    if (!file) {
        perror("Failed to open payload file");
        return NULL;
    }

    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return NULL;
    }

    long size = ftell(file);
    if (size < 0) {
        fclose(file);
        return NULL;
    }

    rewind(file);

    char *buffer = malloc((size_t)size + 1U);
    if (!buffer) {
        fclose(file);
        return NULL;
    }

    size_t bytes_read = fread(buffer, 1, (size_t)size, file);
    buffer[bytes_read] = '\0';

    fclose(file);
    return buffer;
}

static char *json_escape(const char *input) {
    size_t input_len = strlen(input);
    size_t max_len = (input_len * 2U) + 1U;
    char *escaped = malloc(max_len);
    if (!escaped) {
        return NULL;
    }

    char *out = escaped;
    for (const char *p = input; *p; ++p) {
        switch (*p) {
            case '\\':
                *out++ = '\\';
                *out++ = '\\';
                break;
            case '"':
                *out++ = '\\';
                *out++ = '"';
                break;
            case '\n':
                *out++ = '\\';
                *out++ = 'n';
                break;
            case '\r':
                *out++ = '\\';
                *out++ = 'r';
                break;
            case '\t':
                *out++ = '\\';
                *out++ = 't';
                break;
            default:
                *out++ = *p;
                break;
        }
    }

    *out = '\0';
    return escaped;
}

static int post_dummy_telemetry(const char *endpoint, const char *payload, int sequence) {
    if (!is_loopback_endpoint(endpoint)) {
        fprintf(stderr,
                "Refusing to send telemetry to non-loopback endpoint: %s\n"
                "Use a local listener such as http://127.0.0.1:8080/av-test.\n",
                endpoint);
        return 1;
    }

    CURL *curl = curl_easy_init();
    if (!curl) {
        fprintf(stderr, "Failed to initialize libcurl.\n");
        return 1;
    }

    char *escaped_payload = json_escape(payload);
    if (!escaped_payload) {
        curl_easy_cleanup(curl);
        return 1;
    }

    time_t now = time(NULL);
    char body[8192];
    snprintf(body, sizeof(body),
             "{"
             "\"simulation\":true,"
             "\"sequence\":%d,"
             "\"timestamp\":%ld,"
             "\"event_type\":\"SIMULATED_EXFILTRATION_TEST\","
             "\"note\":\"Synthetic AV telemetry test; no real user data is collected.\","
             "\"payload\":\"%s\""
             "}",
             sequence, (long)now, escaped_payload);

    struct curl_slist *headers = NULL;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    headers = curl_slist_append(headers, "X-AV-Test-Simulation: true");

    curl_easy_setopt(curl, CURLOPT_URL, endpoint);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "AV-Safe-Telemetry-Simulator/1.0");
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);

    CURLcode result = curl_easy_perform(curl);
    if (result != CURLE_OK) {
        fprintf(stderr, "POST failed: %s\n", curl_easy_strerror(result));
    }

    free(escaped_payload);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    return result != CURLE_OK;
}

static void print_usage(const char *program) {
    printf("Usage: %s [endpoint] [payload_file]\n", program);
    printf("\n");
    printf("Safe AV telemetry simulator. It creates or reads a dummy payload and sends\n");
    printf("synthetic JSON beacons to a loopback-only endpoint for detection testing.\n");
    printf("\n");
    printf("Defaults:\n");
    printf("  endpoint:     %s\n", DEFAULT_ENDPOINT);
    printf("  payload_file: %s\n", DEFAULT_PAYLOAD_PATH);
    printf("\n");
    printf("Example local listener:\n");
    printf("  python -m http.server 8080\n");
}

int main(int argc, char **argv) {
    const char *endpoint = DEFAULT_ENDPOINT;
    const char *payload_path = DEFAULT_PAYLOAD_PATH;

    if (argc > 1 && (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
        print_usage(argv[0]);
        return 0;
    }

    if (argc > 1) {
        endpoint = argv[1];
    }

    if (argc > 2) {
        payload_path = argv[2];
    }

    printf("Starting safe AV telemetry simulation.\n");
    printf("Endpoint: %s\n", endpoint);
    printf("Payload file: %s\n", payload_path);

    if (!is_loopback_endpoint(endpoint)) {
        fprintf(stderr, "Endpoint validation failed before any network activity.\n");
        fprintf(stderr, "Only localhost/127.0.0.1 endpoints are supported.\n");
        return 1;
    }

    if (write_dummy_payload(payload_path) != 0) {
        return 1;
    }

    char *payload = read_file(payload_path);
    if (!payload) {
        fprintf(stderr, "Could not read dummy payload file.\n");
        return 1;
    }

    curl_global_init(CURL_GLOBAL_DEFAULT);

    int failures = 0;
    for (int i = 1; i <= DEFAULT_BEACON_COUNT; ++i) {
        printf("Sending synthetic beacon %d of %d...\n", i, DEFAULT_BEACON_COUNT);
        failures += post_dummy_telemetry(endpoint, payload, i);
        if (i < DEFAULT_BEACON_COUNT) {
            sleep_seconds(DEFAULT_DELAY_SECONDS);
        }
    }

    curl_global_cleanup();
    free(payload);

    if (failures > 0) {
        printf("Simulation completed with %d failed beacon(s).\n", failures);
        return 1;
    }

    printf("Simulation completed successfully.\n");
    return 0;
}
