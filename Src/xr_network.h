#pragma once
// Сетевой модуль: UDP телеметрия (5005), чанки облака точек (PCLD), TCP команды (5006)
#include "xr_common.h"


// ПОТОКОВОЕ ОБЛАКО ТОЧЕК (UDP STREAMING)

#define MAX_CLOUD_POINTS 40000
#define PC_MAGIC 0x50434C44 // "PCLD"

#pragma pack(push, 1)
typedef struct {
    uint32_t magic;
    uint32_t frame_id;
    uint16_t chunk_idx;
    uint16_t total_chunks;
    uint16_t points_in_chunk;
    uint16_t total_points;
} PointCloudChunkHeader;

typedef struct {
    float x, y, z;
    uint8_t r, g, b, a;
} NetPoint; // 16 байт на точку
#pragma pack(pop)

typedef struct {
    float positions[MAX_CLOUD_POINTS][4];
    unsigned char colors[MAX_CLOUD_POINTS][4];
} ovrPointCloudVertices;

static ovrPointCloudVertices g_pcStaging;
static int g_pcStagingCount = 0;
static bool g_pcDirty = false;
static pthread_mutex_t g_pcMutex = PTHREAD_MUTEX_INITIALIZER;

// СЕТЕВОЙ МОДУЛЬ (UDP TELEMETRY TX/RX + TCP COMMANDS)

#define SERVER_IP "192.168.0.103" // <--- Айпи компа!
#define UDP_PORT 5005
#define TCP_PORT 5006

#pragma pack(push, 1)
typedef struct {
    float pos_x, pos_y, pos_z;
    float quat_x, quat_y, quat_z, quat_w;
    float stick_x, stick_y;
} VrTelemetryPacket;
#pragma pack(pop)

static VrTelemetryPacket g_netTelemetry = {0};
static pthread_mutex_t g_netMutex = PTHREAD_MUTEX_INITIALIZER;
static bool g_netRunning = false;

static void* NetworkThreadFunc(void* arg) {
    // 1. Создаём UDP-сокет (файловый дескриптор для дейтаграмм)
    int udpSock = socket(AF_INET, SOCK_DGRAM, 0);
    if (udpSock < 0) {
        ALOGE("NET: Не удалось создать UDP сокет: %s", strerror(errno));
        return NULL;
    }

    // Переводим UDP-сокет в неблокирующий режим для приёма (RX)
    int flags = fcntl(udpSock, F_GETFL, 0);
    fcntl(udpSock, F_SETFL, flags | O_NONBLOCK);

    struct sockaddr_in serverAddr;
    memset(&serverAddr, 0, sizeof(serverAddr));
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(UDP_PORT);
    inet_pton(AF_INET, SERVER_IP, &serverAddr.sin_addr);

    // 2. Создаём TCP-сокет (надёжный канал для команд)
    int tcpSock = socket(AF_INET, SOCK_STREAM, 0);
    bool tcpConnected = false;
    if (tcpSock >= 0) {
        struct sockaddr_in tcpAddr = serverAddr;
        tcpAddr.sin_port = htons(TCP_PORT);
        struct timeval tv = {1, 0}; // Таймаут подключения 1 сек, чтобы не зависнуть
        setsockopt(tcpSock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        if (connect(tcpSock, (struct sockaddr*)&tcpAddr, sizeof(tcpAddr)) == 0) {
            tcpConnected = true;
            const char* hello = "HELLO_FROM_META_QUEST\n";
            send(tcpSock, hello, strlen(hello), 0);
            fcntl(tcpSock, F_SETFL, O_NONBLOCK);
            ALOGD("NET: TCP подключен к %s:%d", SERVER_IP, TCP_PORT);
        } else {
            ALOGW("NET: TCP не подключился (работаем только по UDP)");
            close(tcpSock);
            tcpSock = -1;
        }
    }

    uint8_t rxBuf[4096];

    while (g_netRunning) {
        // --- TX: Забираем фишку дилера (мьютекс), копируем телеметрию и шлём по UDP ---
        VrTelemetryPacket pktCopy;
        pthread_mutex_lock(&g_netMutex);
        pktCopy = g_netTelemetry;
        pthread_mutex_unlock(&g_netMutex);

        sendto(udpSock, &pktCopy, sizeof(pktCopy), 0,
               (struct sockaddr*)&serverAddr, sizeof(serverAddr));

        // --- RX: Проверяем входящие UDP-пакеты (тестовые и облако точек) ---
        while (true) {
            struct sockaddr_in fromAddr;
            socklen_t fromLen = sizeof(fromAddr);
            ssize_t n = recvfrom(udpSock, rxBuf, sizeof(rxBuf), 0,
                                 (struct sockaddr*)&fromAddr, &fromLen);
            if (n <= 0) break; // Очередь пакетов пуста, выходим из while

            if (n == 12) {
                float* f = (float*)rxBuf;
                ALOGD("NET UDP RX TEST: [%.2f, %.2f, %.2f]", f[0], f[1], f[2]);
            } else if (n >= (ssize_t)sizeof(PointCloudChunkHeader)) {
                PointCloudChunkHeader* hdr = (PointCloudChunkHeader*)rxBuf;
                if (hdr->magic == PC_MAGIC) {
                    size_t expectedBytes = sizeof(PointCloudChunkHeader) + hdr->points_in_chunk * sizeof(NetPoint);
                    if ((size_t)n >= expectedBytes) {
                        NetPoint* pts = (NetPoint*)(rxBuf + sizeof(PointCloudChunkHeader));
                        int startIdx = hdr->chunk_idx * 64; // Чанки по 64 точки

                        pthread_mutex_lock(&g_pcMutex);
                        for (int i = 0; i < hdr->points_in_chunk; i++) {
                            int idx = startIdx + i;
                            if (idx >= MAX_CLOUD_POINTS) break;
                            g_pcStaging.positions[idx][0] = pts[i].x;
                            g_pcStaging.positions[idx][1] = pts[i].y;
                            g_pcStaging.positions[idx][2] = pts[i].z;
                            g_pcStaging.positions[idx][3] = 1.0f;

                            g_pcStaging.colors[idx][0] = pts[i].r;
                            g_pcStaging.colors[idx][1] = pts[i].g;
                            g_pcStaging.colors[idx][2] = pts[i].b;
                            g_pcStaging.colors[idx][3] = pts[i].a;
                        }
                        if (hdr->total_points <= MAX_CLOUD_POINTS) {
                            g_pcStagingCount = hdr->total_points;
                        }
                        // Когда пришёл последний кусок (или каждые несколько кусков) — помечаем буфер для GPU
                        if (hdr->chunk_idx == hdr->total_chunks - 1) {
                            g_pcDirty = true;
                        }
                        pthread_mutex_unlock(&g_pcMutex);
                    }
                }
            }
        }

        // --- RX: Проверяем входящие TCP-команды ---
        if (tcpConnected && tcpSock >= 0) {
            ssize_t tn = recv(tcpSock, rxBuf, sizeof(rxBuf) - 1, 0);
            if (tn > 0) {
                rxBuf[tn] = '\0';
                ALOGD("NET TCP RX команда: %s", (char*)rxBuf);
                if (strstr((char*)rxBuf, "CMD:TOGGLE_AR") != NULL) {
                    g_arMode = !g_arMode;
                    ALOGD("NET: Режим переключён с сервера -> %s", g_arMode ? "AR" : "VR");
                }
            } else if (tn == 0) {
                ALOGW("NET: Сервер закрыл TCP соединение");
                close(tcpSock);
                tcpConnected = false;
            }
        }

        usleep(20000); // Пауза 20 мс -> ~50 пакетов в секунду
    }

    if (tcpSock >= 0) close(tcpSock);
    close(udpSock);
    return NULL;
}

