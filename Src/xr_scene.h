#pragma once
// Шейдеры (gl_PointSize), сцена (PointCloud VBO + QuadSwapChain) и контроллеры
#include "xr_common.h"
#include "xr_network.h"
#include "xr_gl_utils.h"

static const char VERTEX_SHADER[] =
        "#version 300 es\n"
        "in vec4 vertexPosition;\n"
        "in vec4 vertexColor;\n"
        "uniform mat4 viewProjectionMatrix;\n"
        "uniform mat4 modelMatrix;\n"
        "out vec4 fragmentColor;\n"
        "void main()\n"
        "{\n"
        // Принудительно задаем W=1.0, защищаясь от битого VBO
        " vec4 realPos = vec4(vertexPosition.xyz, 1.0);\n"
        " vec4 clipPos = viewProjectionMatrix * ( modelMatrix * realPos );\n"
        " gl_Position = clipPos;\n"
        " gl_PointSize = clamp(5.0 / clipPos.w, 1.5, 6.0);\n"
        " fragmentColor = vertexColor;\n"
        "}\n";

static const char FRAGMENT_SHADER[] =
        "#version 300 es\n"
        "in lowp vec4 fragmentColor;\n"
        "out lowp vec4 outColor;\n"
        "void main()\n"
        "{\n"
        " outColor = fragmentColor;\n"
        "}\n";


/*
================================================================================

ovrTrackedController

================================================================================
*/

typedef struct {
    bool Active;
    XrPosef Pose;
} ovrTrackedController;

static void ovrTrackedController_Clear(ovrTrackedController *controller) {
    controller->Active = false;
    XrPosef_CreateIdentity(&controller->Pose);
}

/*
================================================================================

ovrScene

================================================================================
*/

enum ovrBackgroundType {
    BACKGROUND_NONE,
    BACKGROUND_CUBEMAP,
    BACKGROUND_EQUIRECT,
    MAX_BACKGROUND_TYPES
};

typedef struct {
    bool CreatedScene;
    bool CreatedVAOs;
    ovrProgram Program;
    ovrGeometry GroundPlane;
    ovrGeometry Box;
    ovrTrackedController TrackedController[4]; // left aim, left grip, right aim, right grip

    ovrSwapChain CubeMapSwapChain;
    XrSwapchainImageOpenGLESKHR *CubeMapSwapChainImage;
    ovrSwapChain EquirectSwapChain;
    XrSwapchainImageOpenGLESKHR *EquirectSwapChainImage;
    ovrSwapChain CylinderSwapChain;
    XrSwapchainImageOpenGLESKHR *CylinderSwapChainImage;
    ovrSwapChain QuadSwapChain;
    XrSwapchainImageOpenGLESKHR *QuadSwapChainImage;

    enum ovrBackgroundType BackGroundType;
    ovrGeometry PointCloud;
} ovrScene;

static void ovrScene_Clear(ovrScene *scene) {
    scene->CreatedScene = false;
    scene->CreatedVAOs = false;
    ovrProgram_Clear(&scene->Program);
    ovrGeometry_Clear(&scene->GroundPlane);
    ovrGeometry_Clear(&scene->Box);
    ovrGeometry_Clear(&scene->PointCloud);
    for (int i = 0; i < 4; i++) {
        ovrTrackedController_Clear(&scene->TrackedController[i]);
    }

    scene->CubeMapSwapChain.Handle = XR_NULL_HANDLE;
    scene->CubeMapSwapChain.Width = 0;
    scene->CubeMapSwapChain.Height = 0;
    scene->CubeMapSwapChainImage = NULL;
    scene->EquirectSwapChain.Handle = XR_NULL_HANDLE;
    scene->EquirectSwapChain.Width = 0;
    scene->EquirectSwapChain.Height = 0;
    scene->EquirectSwapChainImage = NULL;
    scene->CylinderSwapChain.Handle = XR_NULL_HANDLE;
    scene->CylinderSwapChain.Width = 0;
    scene->CylinderSwapChain.Height = 0;
    scene->CylinderSwapChainImage = NULL;
    scene->QuadSwapChain.Handle = XR_NULL_HANDLE;
    scene->QuadSwapChain.Width = 0;
    scene->QuadSwapChain.Height = 0;
    scene->QuadSwapChainImage = NULL;

    scene->BackGroundType = BACKGROUND_NONE;
}

static bool ovrScene_IsCreated(ovrScene *scene) {
    return scene->CreatedScene;
}

static void ovrScene_CreateVAOs(ovrScene *scene) {
    if (!scene->CreatedVAOs) {
        ovrGeometry_CreateVAO(&scene->GroundPlane);
        ovrGeometry_CreateVAO(&scene->Box);
        ovrGeometry_CreateVAO(&scene->PointCloud);
        scene->CreatedVAOs = true;
    }
}

static void ovrScene_DestroyVAOs(ovrScene *scene) {
    if (scene->CreatedVAOs) {
        ovrGeometry_DestroyVAO(&scene->GroundPlane);
        ovrGeometry_DestroyVAO(&scene->Box);
        ovrGeometry_DestroyVAO(&scene->PointCloud);
        scene->CreatedVAOs = false;
    }
}

static void
ovrScene_Create(AAssetManager *amgr, XrInstance instance, XrSession session, ovrScene *scene) {
    // =========================================================================
    // // 1. СТАРЫЙ 3D-МИР (Пол и кубы)
    // =========================================================================
    {
        ovrProgram_Create(&scene->Program, VERTEX_SHADER, FRAGMENT_SHADER);
        ovrGeometry_CreateGroundPlane(&scene->GroundPlane);
        ovrGeometry_CreateBox(&scene->Box);

        // --- СОЗДАЕМ ОБЛАКО ТОЧЕК КАК РОДНОЙ OVR_GEOMETRY ---
        static ovrPointCloudVertices pcVertices; // static, чтобы не забить стек!
        memset(&pcVertices, 0, sizeof(pcVertices));

        // Стартовые 500 тестовых точек до прихода первого скана с ПК
        int initialPoints = 500;
        for (int i = 0; i < initialPoints; i++) {
            pcVertices.positions[i][0] = ((float)rand() / (float)RAND_MAX - 0.5f) * 3.0f;
            pcVertices.positions[i][1] = 0.2f + ((float)rand() / (float)RAND_MAX) * 1.5f;
            pcVertices.positions[i][2] = -1.5f - ((float)rand() / (float)RAND_MAX) * 3.0f;
            pcVertices.positions[i][3] = 1.0f;

            pcVertices.colors[i][0] = 0;
            pcVertices.colors[i][1] = 255;
            pcVertices.colors[i][2] = 50;
            pcVertices.colors[i][3] = 255;
        }

        ovrGeometry *pc = &scene->PointCloud;
        ovrGeometry_Clear(pc);
        pc->VertexCount = initialPoints;
        pc->IndexCount = 0;

        pc->VertexAttribs[0].Index = VERTEX_ATTRIBUTE_LOCATION_POSITION;
        pc->VertexAttribs[0].Size = 4;
        pc->VertexAttribs[0].Type = GL_FLOAT;
        pc->VertexAttribs[0].Normalized = false;
        pc->VertexAttribs[0].Stride = sizeof(pcVertices.positions[0]);
        pc->VertexAttribs[0].Pointer = (const GLvoid *)offsetof(ovrPointCloudVertices, positions);

        pc->VertexAttribs[1].Index = VERTEX_ATTRIBUTE_LOCATION_COLOR;
        pc->VertexAttribs[1].Size = 4;
        pc->VertexAttribs[1].Type = GL_UNSIGNED_BYTE;
        pc->VertexAttribs[1].Normalized = true;
        pc->VertexAttribs[1].Stride = sizeof(pcVertices.colors[0]);
        pc->VertexAttribs[1].Pointer = (const GLvoid *)offsetof(ovrPointCloudVertices, colors);

        GL(glGenBuffers(1, &pc->VertexBuffer));
        GL(glBindBuffer(GL_ARRAY_BUFFER, pc->VertexBuffer));
        GL(glBufferData(GL_ARRAY_BUFFER, sizeof(ovrPointCloudVertices), &pcVertices, GL_DYNAMIC_DRAW));
        GL(glBindBuffer(GL_ARRAY_BUFFER, 0));

        // Вызываем создание всех VAO (включая PointCloud!)
        ovrScene_CreateVAOs(scene);
    }

    // =========================================================================
    // 2. НАШ МОДУЛЬ: ВИРТУАЛЬНЫЙ ЭКРАН (QUAD LAYER)
    // Загрузка PNG и создание ровно одного рабочего SwapChain.
    // =========================================================================
    {
        // 1. Декодируем image.png через stb_image
        AAsset *asset = AAssetManager_open(amgr, "image.png", AASSET_MODE_BUFFER);
        int imgWidth = 0, imgHeight = 0, channels = 0;
        uint32_t *texData = NULL;

        if (asset) {
            off_t fileSize = AAsset_getLength(asset);
            const void* fileBuffer = AAsset_getBuffer(asset);

            // Переворачиваем картинку по вертикали под систему координат OpenGL ES (Y снизу вверх)
            stbi_set_flip_vertically_on_load(true);

            texData = (uint32_t*)stbi_load_from_memory(
                    (const stbi_uc*)fileBuffer, (int)fileSize, &imgWidth, &imgHeight, &channels, 4);

            AAsset_close(asset);
        }

        // Запасная заглушка, если файл не найден в assets
        if (!texData) {
            ALOGE("Внимание: image.png не найден в assets, рисуем заглушку!");
            imgWidth = 256;
            imgHeight = 256;
            texData = (uint32_t *) malloc(imgWidth * imgHeight * sizeof(uint32_t));
            for (int i = 0; i < imgWidth * imgHeight; i++) {
                texData[i] = 0xFF00FF00;
            }
        }

        // 2. Создаем swapchain под реальный размер картинки
        XrSwapchainCreateInfo swapChainCreateInfo = {XR_TYPE_SWAPCHAIN_CREATE_INFO};
        swapChainCreateInfo.createFlags = XR_SWAPCHAIN_CREATE_STATIC_IMAGE_BIT;
        swapChainCreateInfo.usageFlags =
                XR_SWAPCHAIN_USAGE_SAMPLED_BIT | XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
        swapChainCreateInfo.format = GL_SRGB8_ALPHA8;
        swapChainCreateInfo.sampleCount = 1;
        swapChainCreateInfo.width = imgWidth;
        swapChainCreateInfo.height = imgHeight;
        swapChainCreateInfo.faceCount = 1;
        swapChainCreateInfo.arraySize = 1;
        swapChainCreateInfo.mipCount = 1;

        scene->QuadSwapChain.Width = swapChainCreateInfo.width;
        scene->QuadSwapChain.Height = swapChainCreateInfo.height;

        OXR(xrCreateSwapchain(session, &swapChainCreateInfo, &scene->QuadSwapChain.Handle));

        uint32_t length = 0;
        OXR(xrEnumerateSwapchainImages(scene->QuadSwapChain.Handle, 0, &length, NULL));
        scene->QuadSwapChainImage =
                (XrSwapchainImageOpenGLESKHR *) malloc(
                        length * sizeof(XrSwapchainImageOpenGLESKHR));
        for (uint32_t i = 0; i < length; i++) {
            scene->QuadSwapChainImage[i].type = XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR;
            scene->QuadSwapChainImage[i].next = NULL;
        }
        OXR(xrEnumerateSwapchainImages(
                scene->QuadSwapChain.Handle,
                length,
                &length,
                (XrSwapchainImageBaseHeader *) scene->QuadSwapChainImage));

        // 3. Загружаем пиксели в текстуру OpenGL
        const int texId = scene->QuadSwapChainImage[0].image;
        glBindTexture(GL_TEXTURE_2D, texId);
        glTexSubImage2D(
                GL_TEXTURE_2D,
                0,
                0,
                0,
                imgWidth,
                imgHeight,
                GL_RGBA,
                GL_UNSIGNED_BYTE,
                texData);

        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        GLfloat borderColor[] = {0.0f, 0.0f, 0.0f, 0.0f};
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, borderColor);
        glBindTexture(GL_TEXTURE_2D, 0);

        stbi_image_free(texData);

        // 4. Завершаем инициализацию статического свопчейна
        uint32_t index = 0;
        XrSwapchainImageAcquireInfo acquireInfo = {XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        OXR(xrAcquireSwapchainImage(scene->QuadSwapChain.Handle, &acquireInfo, &index));

        XrSwapchainImageWaitInfo waitInfo = {XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
        OXR(xrWaitSwapchainImage(scene->QuadSwapChain.Handle, &waitInfo));

        XrSwapchainImageReleaseInfo releaseInfo = {XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        OXR(xrReleaseSwapchainImage(scene->QuadSwapChain.Handle, &releaseInfo));
    }

    scene->CreatedScene = true;
}

    static void ovrScene_Destroy(ovrScene *scene) {
        ovrScene_DestroyVAOs(scene);

        ovrProgram_Destroy(&scene->Program);
        ovrGeometry_Destroy(&scene->GroundPlane);
        ovrGeometry_Destroy(&scene->Box);

        // Cubemap is optional
        if (scene->CubeMapSwapChain.Handle != XR_NULL_HANDLE) {
            OXR(xrDestroySwapchain(scene->CubeMapSwapChain.Handle));
        }
        if (scene->CubeMapSwapChainImage != NULL) {
            free(scene->CubeMapSwapChainImage);
        }
        OXR(xrDestroySwapchain(scene->EquirectSwapChain.Handle));
        free(scene->EquirectSwapChainImage);
        OXR(xrDestroySwapchain(scene->CylinderSwapChain.Handle));
        free(scene->CylinderSwapChainImage);
        OXR(xrDestroySwapchain(scene->QuadSwapChain.Handle));
        free(scene->QuadSwapChainImage);

        ovrGeometry_Destroy(&scene->PointCloud);
        scene->CreatedScene = false;
    }
