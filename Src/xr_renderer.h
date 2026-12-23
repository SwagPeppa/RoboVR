#pragma once
// Стерео-рендерер кадра, положение виртуального робота (g_robot*) и Foveation
#include "xr_common.h"
#include "xr_gl_utils.h"
#include "xr_scene.h"


/*
================================================================================

ovrRenderer

================================================================================
*/

    typedef struct {
        ovrFramebuffer FrameBuffer[ovrMaxNumEyes];
    } ovrRenderer;

    static void ovrRenderer_Clear(ovrRenderer *renderer) {
        for (int eye = 0; eye < ovrMaxNumEyes; eye++) {
            ovrFramebuffer_Clear(&renderer->FrameBuffer[eye]);
        }
    }

    static void ovrRenderer_Create(
            XrSession session,
            ovrRenderer *renderer,
            int suggestedEyeTextureWidth,
            int suggestedEyeTextureHeight) {
        // Create the frame buffers.
        for (int eye = 0; eye < ovrMaxNumEyes; eye++) {
            ovrFramebuffer_Create(
                    session,
                    &renderer->FrameBuffer[eye],
                    GL_SRGB8_ALPHA8,
                    suggestedEyeTextureWidth,
                    suggestedEyeTextureHeight,
                    NUM_MULTI_SAMPLES);
        }
    }

    static void ovrRenderer_Destroy(ovrRenderer *renderer) {
        for (int eye = 0; eye < ovrMaxNumEyes; eye++) {
            ovrFramebuffer_Destroy(&renderer->FrameBuffer[eye]);
        }
    }

    typedef struct {
        XrMatrix4x4f ViewMatrix[ovrMaxNumEyes];
        XrMatrix4x4f ProjectionMatrix[ovrMaxNumEyes];
    } ovrSceneMatrices;
    static float g_robotX = 0.0f;
    static float g_robotY = 0.0f;
    static float g_robotZ = -2.0f;
    static float g_robotYaw = 0.0f;
    static void ovrRenderer_RenderFrame(
            ovrRenderer *renderer,
            const ovrScene *scene,
            const ovrSceneMatrices *sceneMatrices) {
        // Let the background layer show through if one is present.
        float clearAlpha = 1.0f;
        if (scene->BackGroundType != BACKGROUND_NONE) {
            clearAlpha = 0.0f;
        }

        for (int eye = 0; eye < ovrMaxNumEyes; eye++) {
            ovrFramebuffer *frameBuffer = &renderer->FrameBuffer[eye];

            ovrFramebuffer_Acquire(frameBuffer);

            // Set the current framebuffer.
            ovrFramebuffer_SetCurrent(frameBuffer);

            GL(glUseProgram(scene->Program.Program));

            XrMatrix4x4f modelMatrix;
            XrMatrix4x4f_CreateIdentity(&modelMatrix);
            glUniformMatrix4fv(
                    scene->Program.UniformLocation[MODEL_MATRIX], 1, GL_FALSE, &modelMatrix.m[0]);

            XrMatrix4x4f viewProjMatrix;
            XrMatrix4x4f_Multiply(
                    &viewProjMatrix,
                    &sceneMatrices->ProjectionMatrix[eye],
                    &sceneMatrices->ViewMatrix[eye]);
            glUniformMatrix4fv(
                    scene->Program.UniformLocation[VIEW_PROJ_MATRIX], 1, GL_FALSE, &viewProjMatrix.m[0]);

            GL(glEnable(GL_SCISSOR_TEST));
            GL(glDepthMask(GL_TRUE));
            GL(glEnable(GL_DEPTH_TEST));
            GL(glDepthFunc(GL_LEQUAL));
            GL(glDisable(GL_CULL_FACE));
            GL(glViewport(0, 0, frameBuffer->Width, frameBuffer->Height));
            GL(glScissor(0, 0, frameBuffer->Width, frameBuffer->Height));

            if (g_arMode) {
                GL(glClearColor(0.0f, 0.0f, 0.0f, 0.0f)); // Прозрачный фон для AR
            } else {
                GL(glClearColor(0.85f, 0.85f, 0.85f, 1.0f)); // Серый фон для VR
            }
            GL(glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT));

            // Отрисовка пола
            if (!g_arMode) {
                GL(glBindVertexArray(scene->GroundPlane.VertexArrayObject));
                GL(glDrawElements(GL_TRIANGLES, scene->GroundPlane.IndexCount, GL_UNSIGNED_SHORT,
                                  NULL));
            }

            // Отрисовка облака точек (на той же матрице мира, что и пол!)
            GL(glBindVertexArray(scene->PointCloud.VertexArrayObject));
            GL(glDrawArrays(GL_POINTS, 0, scene->PointCloud.VertexCount));

            // Отрисовка контроллеров
            for (int i = 0; i < 4; i++) {
                if (scene->TrackedController[i].Active == false) {
                    continue;
                }
                XrMatrix4x4f pose;
                XrMatrix4x4f_CreateFromRigidTransform(&pose, &scene->TrackedController[i].Pose);
                XrMatrix4x4f scale;
                if (i & 1) {
                    XrMatrix4x4f_CreateScale(&scale, 0.03f, 0.03f, 0.03f);
                } else {
                    XrMatrix4x4f_CreateScale(&scale, 0.02f, 0.02f, 0.06f);
                }
                XrMatrix4x4f model;
                XrMatrix4x4f_Multiply(&model, &pose, &scale);
                glUniformMatrix4fv(
                        scene->Program.UniformLocation[MODEL_MATRIX], 1, GL_FALSE, &model.m[0]);
                GL(glBindVertexArray(scene->Box.VertexArrayObject));
                GL(glDrawElements(GL_TRIANGLES, scene->Box.IndexCount, GL_UNSIGNED_SHORT, NULL));
            }

            // --- ОТРИСОВКА РОБОТА ---
            XrMatrix4x4f robotTrans;
            XrMatrix4x4f_CreateTranslation(&robotTrans, g_robotX, g_robotY, g_robotZ);

            XrVector3f yAxis = {0.0f, 1.0f, 0.0f};
            XrQuaternionf robotQuat;
            XrQuaternionf_CreateFromAxisAngle(&robotQuat, &yAxis, g_robotYaw);

            XrMatrix4x4f robotRot;
            XrMatrix4x4f_CreateFromQuaternion(&robotRot, &robotQuat);

            XrMatrix4x4f robotScale;
            XrMatrix4x4f_CreateScale(&robotScale, 0.15f, 0.08f, 0.35f);

            XrMatrix4x4f robotModelTemp;
            XrMatrix4x4f_Multiply(&robotModelTemp, &robotRot, &robotScale);
            XrMatrix4x4f robotModel;
            XrMatrix4x4f_Multiply(&robotModel, &robotTrans, &robotModelTemp);

            glUniformMatrix4fv(
                    scene->Program.UniformLocation[MODEL_MATRIX], 1, GL_FALSE, &robotModel.m[0]);
            GL(glBindVertexArray(scene->Box.VertexArrayObject));
            GL(glDrawElements(GL_TRIANGLES, scene->Box.IndexCount, GL_UNSIGNED_SHORT, NULL));

            ovrFramebuffer_Resolve(frameBuffer);
            ovrFramebuffer_Release(frameBuffer);
        }

        ovrFramebuffer_SetNone();
    }

    static void ovrRenderer_SetFoveation(
            XrInstance *instance,
            XrSession *session,
            ovrRenderer *renderer,
            XrFoveationLevelFB level,
            float verticalOffset,
            XrFoveationDynamicFB dynamic) {
        PFN_xrCreateFoveationProfileFB pfnCreateFoveationProfileFB;
        OXR(xrGetInstanceProcAddr(
                *instance,
                "xrCreateFoveationProfileFB",
                (PFN_xrVoidFunction *) (&pfnCreateFoveationProfileFB)));

        PFN_xrDestroyFoveationProfileFB pfnDestroyFoveationProfileFB;
        OXR(xrGetInstanceProcAddr(
                *instance,
                "xrDestroyFoveationProfileFB",
                (PFN_xrVoidFunction *) (&pfnDestroyFoveationProfileFB)));

        PFN_xrUpdateSwapchainFB pfnUpdateSwapchainFB;
        OXR(xrGetInstanceProcAddr(
                *instance, "xrUpdateSwapchainFB", (PFN_xrVoidFunction *) (&pfnUpdateSwapchainFB)));

        for (int eye = 0; eye < ovrMaxNumEyes; eye++) {
            XrFoveationLevelProfileCreateInfoFB levelProfileCreateInfo = {
                    XR_TYPE_FOVEATION_LEVEL_PROFILE_CREATE_INFO_FB};
            levelProfileCreateInfo.level = level;
            levelProfileCreateInfo.verticalOffset = verticalOffset;
            levelProfileCreateInfo.dynamic = dynamic;

            XrFoveationProfileCreateInfoFB profileCreateInfo = {
                    XR_TYPE_FOVEATION_PROFILE_CREATE_INFO_FB};
            profileCreateInfo.next = &levelProfileCreateInfo;

            XrFoveationProfileFB foveationProfile;

            pfnCreateFoveationProfileFB(*session, &profileCreateInfo, &foveationProfile);

            XrSwapchainStateFoveationFB foveationUpdateState = {
                    XR_TYPE_SWAPCHAIN_STATE_FOVEATION_FB};
            foveationUpdateState.profile = foveationProfile;

            pfnUpdateSwapchainFB(
                    renderer->FrameBuffer[eye].ColorSwapChain.Handle,
                    (XrSwapchainStateBaseHeaderFB *) (&foveationUpdateState));

            pfnDestroyFoveationProfileFB(foveationProfile);
        }
    }

