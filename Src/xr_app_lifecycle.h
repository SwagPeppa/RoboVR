#pragma once
// Жизненный цикл ovrApp, события OpenXR/Android и обёртки OpenXR Actions
#include "xr_common.h"
#include "xr_gl_utils.h"
#include "xr_scene.h"
#include "xr_renderer.h"

/*
================================================================================

ovrApp

================================================================================
*/

    typedef struct {
        ovrEgl Egl;
        bool Resumed;
        bool Focused;

        XrInstance Instance;
        XrSession Session;
        XrViewConfigurationProperties ViewportConfig;
        XrViewConfigurationView ViewConfigurationView[ovrMaxNumEyes];
        XrSystemId SystemId;
        XrSpace HeadSpace;
        XrSpace LocalSpace;
        XrSpace StageSpace;
        XrSpace FakeStageSpace;
        XrSpace CurrentSpace;
        XrPassthroughFB PassthroughHandle;
        XrPassthroughLayerFB PassthroughLayer;
        bool SessionActive;

        ovrScene Scene;

        float *SupportedDisplayRefreshRates;
        uint32_t RequestedDisplayRefreshRateIndex;
        uint32_t NumSupportedDisplayRefreshRates;
        PFN_xrGetDisplayRefreshRateFB pfnGetDisplayRefreshRate;
        PFN_xrRequestDisplayRefreshRateFB pfnRequestDisplayRefreshRate;

        int SwapInterval;
        int CpuLevel;
        int GpuLevel;
        // These threads will be marked as performance threads.
        int MainThreadTid;
        int RenderThreadTid;
        ovrCompositorLayer_Union Layers[ovrMaxLayerCount];
        int LayerCount;

        bool TouchPadDownLastFrame;
        ovrRenderer Renderer;
    } ovrApp;

    static void ovrApp_Clear(ovrApp *app) {
        app->Resumed = false;
        app->Focused = false;
        app->Instance = XR_NULL_HANDLE;
        app->Session = XR_NULL_HANDLE;
        memset(&app->ViewportConfig, 0, sizeof(XrViewConfigurationProperties));
        memset(&app->ViewConfigurationView, 0, ovrMaxNumEyes * sizeof(XrViewConfigurationView));
        app->SystemId = XR_NULL_SYSTEM_ID;
        app->HeadSpace = XR_NULL_HANDLE;
        app->LocalSpace = XR_NULL_HANDLE;
        app->StageSpace = XR_NULL_HANDLE;
        app->FakeStageSpace = XR_NULL_HANDLE;
        app->CurrentSpace = XR_NULL_HANDLE;
        app->SessionActive = false;
        app->SupportedDisplayRefreshRates = NULL;
        app->RequestedDisplayRefreshRateIndex = 0;
        app->NumSupportedDisplayRefreshRates = 0;
        app->pfnGetDisplayRefreshRate = NULL;
        app->pfnRequestDisplayRefreshRate = NULL;
        app->SwapInterval = 1;
        memset(app->Layers, 0, sizeof(ovrCompositorLayer_Union) * ovrMaxLayerCount);
        app->LayerCount = 0;
        app->CpuLevel = 2;
        app->GpuLevel = 2;
        app->MainThreadTid = 0;
        app->RenderThreadTid = 0;
        app->TouchPadDownLastFrame = false;

        ovrEgl_Clear(&app->Egl);
        ovrScene_Clear(&app->Scene);
        ovrRenderer_Clear(&app->Renderer);
    }

    static void ovrApp_Destroy(ovrApp *app) {
        if (app->SupportedDisplayRefreshRates != NULL) {
            free(app->SupportedDisplayRefreshRates);
        }

        ovrApp_Clear(app);
    }

    static void ovrApp_HandleSessionStateChanges(ovrApp *app, XrSessionState state) {
        if (state == XR_SESSION_STATE_READY) {
            assert(app->Resumed);
            assert(app->SessionActive == false);

            XrSessionBeginInfo sessionBeginInfo = {XR_TYPE_SESSION_BEGIN_INFO};
            sessionBeginInfo.primaryViewConfigurationType = app->ViewportConfig.viewConfigurationType;

            XrResult result;
            OXR(result = xrBeginSession(app->Session, &sessionBeginInfo));

            app->SessionActive = (result == XR_SUCCESS);

            // Set session state once we have entered VR mode and have a valid session object.
            if (app->SessionActive) {
                XrPerfSettingsLevelEXT cpuPerfLevel = XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT;
                switch (app->CpuLevel) {
                    case 0:
                        cpuPerfLevel = XR_PERF_SETTINGS_LEVEL_POWER_SAVINGS_EXT;
                        break;
                    case 1:
                        cpuPerfLevel = XR_PERF_SETTINGS_LEVEL_SUSTAINED_LOW_EXT;
                        break;
                    case 2:
                        cpuPerfLevel = XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT;
                        break;
                    case 3:
                        cpuPerfLevel = XR_PERF_SETTINGS_LEVEL_BOOST_EXT;
                        break;
                    default:
                        ALOGE("Invalid CPU level %d", app->CpuLevel);
                        break;
                }

                XrPerfSettingsLevelEXT gpuPerfLevel = XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT;
                switch (app->GpuLevel) {
                    case 0:
                        gpuPerfLevel = XR_PERF_SETTINGS_LEVEL_POWER_SAVINGS_EXT;
                        break;
                    case 1:
                        gpuPerfLevel = XR_PERF_SETTINGS_LEVEL_SUSTAINED_LOW_EXT;
                        break;
                    case 2:
                        gpuPerfLevel = XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT;
                        break;
                    case 3:
                        gpuPerfLevel = XR_PERF_SETTINGS_LEVEL_BOOST_EXT;
                        break;
                    default:
                        ALOGE("Invalid GPU level %d", app->GpuLevel);
                        break;
                }

                PFN_xrPerfSettingsSetPerformanceLevelEXT pfnPerfSettingsSetPerformanceLevelEXT = NULL;
                OXR(xrGetInstanceProcAddr(
                        app->Instance,
                        "xrPerfSettingsSetPerformanceLevelEXT",
                        (PFN_xrVoidFunction *) (&pfnPerfSettingsSetPerformanceLevelEXT)));

                OXR(pfnPerfSettingsSetPerformanceLevelEXT(
                        app->Session, XR_PERF_SETTINGS_DOMAIN_CPU_EXT, cpuPerfLevel));
                OXR(pfnPerfSettingsSetPerformanceLevelEXT(
                        app->Session, XR_PERF_SETTINGS_DOMAIN_GPU_EXT, gpuPerfLevel));

                PFN_xrSetAndroidApplicationThreadKHR pfnSetAndroidApplicationThreadKHR = NULL;
                OXR(xrGetInstanceProcAddr(
                        app->Instance,
                        "xrSetAndroidApplicationThreadKHR",
                        (PFN_xrVoidFunction *) (&pfnSetAndroidApplicationThreadKHR)));

                OXR(pfnSetAndroidApplicationThreadKHR(
                        app->Session, XR_ANDROID_THREAD_TYPE_APPLICATION_MAIN_KHR,
                        app->MainThreadTid));
                OXR(pfnSetAndroidApplicationThreadKHR(
                        app->Session, XR_ANDROID_THREAD_TYPE_RENDERER_MAIN_KHR,
                        app->RenderThreadTid));
            }
        } else if (state == XR_SESSION_STATE_STOPPING) {
            assert(app->Resumed == false);
            assert(app->SessionActive);

            OXR(xrEndSession(app->Session));
            app->SessionActive = false;
        }
    }

    static void ovrApp_HandleXrEvents(ovrApp *app) {
        XrEventDataBuffer eventDataBuffer = {XR_TYPE_EVENT_DATA_BUFFER};

        // Poll for events
        for (;;) {
            XrEventDataBaseHeader *baseEventHeader = (XrEventDataBaseHeader *) (&eventDataBuffer);
            baseEventHeader->type = XR_TYPE_EVENT_DATA_BUFFER;
            baseEventHeader->next = NULL;
            XrResult r;
            OXR(r = xrPollEvent(app->Instance, &eventDataBuffer));
            if (r != XR_SUCCESS) {
                break;
            }

            switch (baseEventHeader->type) {
                case XR_TYPE_EVENT_DATA_EVENTS_LOST:
                    ALOGV("xrPollEvent: received XR_TYPE_EVENT_DATA_EVENTS_LOST event");
                    break;
                case XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING: {
                    const XrEventDataInstanceLossPending *instance_loss_pending_event =
                            (XrEventDataInstanceLossPending *) (baseEventHeader);
                    ALOGV(
                            "xrPollEvent: received XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING event: time %f",
                            FromXrTime(instance_loss_pending_event->lossTime));
                }
                    break;
                case XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED:
                    ALOGV("xrPollEvent: received XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED event");
                    break;
                case XR_TYPE_EVENT_DATA_PERF_SETTINGS_EXT: {
                    const XrEventDataPerfSettingsEXT *perf_settings_event =
                            (XrEventDataPerfSettingsEXT *) (baseEventHeader);
                    ALOGV(
                            "xrPollEvent: received XR_TYPE_EVENT_DATA_PERF_SETTINGS_EXT event: type %d subdomain %d : level %d -> level %d",
                            perf_settings_event->type,
                            perf_settings_event->subDomain,
                            perf_settings_event->fromLevel,
                            perf_settings_event->toLevel);
                }
                    break;
                case XR_TYPE_EVENT_DATA_DISPLAY_REFRESH_RATE_CHANGED_FB: {
                    const XrEventDataDisplayRefreshRateChangedFB *refresh_rate_changed_event =
                            (XrEventDataDisplayRefreshRateChangedFB *) (baseEventHeader);
                    ALOGV(
                            "xrPollEvent: received XR_TYPE_EVENT_DATA_DISPLAY_REFRESH_RATE_CHANGED_FB event: fromRate %f -> toRate %f",
                            refresh_rate_changed_event->fromDisplayRefreshRate,
                            refresh_rate_changed_event->toDisplayRefreshRate);
                }
                    break;
                case XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING: {
                    XrEventDataReferenceSpaceChangePending *ref_space_change_event =
                            (XrEventDataReferenceSpaceChangePending *) (baseEventHeader);
                    ALOGV(
                            "xrPollEvent: received XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING event: changed space: %d for session %p at time %f",
                            ref_space_change_event->referenceSpaceType,
                            (void *) ref_space_change_event->session,
                            FromXrTime(ref_space_change_event->changeTime));
                }
                    break;
                case XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED: {
                    const XrEventDataSessionStateChanged *session_state_changed_event =
                            (XrEventDataSessionStateChanged *) (baseEventHeader);
                    ALOGV(
                            "xrPollEvent: received XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED: %d for session %p at time %f",
                            session_state_changed_event->state,
                            (void *) session_state_changed_event->session,
                            FromXrTime(session_state_changed_event->time));

                    switch (session_state_changed_event->state) {
                        case XR_SESSION_STATE_FOCUSED:
                            app->Focused = true;
                            break;
                        case XR_SESSION_STATE_VISIBLE:
                            app->Focused = false;
                            break;
                        case XR_SESSION_STATE_READY:
                        case XR_SESSION_STATE_STOPPING:
                            ovrApp_HandleSessionStateChanges(app,
                                                             session_state_changed_event->state);
                            break;
                        default:
                            break;
                    }
                }
                    break;
                default:
                    ALOGV("xrPollEvent: Unknown event");
                    break;
            }
        }
    }

/*
================================================================================

Native Activity

================================================================================
*/

/**
 * Process the next main command.
 */
    static void app_handle_cmd(struct android_app *app, int32_t cmd) {
        ovrApp *appState = (ovrApp *) app->userData;

        switch (cmd) {
            // There is no APP_CMD_CREATE. The ANativeActivity creates the
            // application thread from onCreate(). The application thread
            // then calls android_main().
            case APP_CMD_START: {
                ALOGV("onStart()");
                ALOGV("    APP_CMD_START");
                break;
            }
            case APP_CMD_RESUME: {
                ALOGV("onResume()");
                ALOGV("    APP_CMD_RESUME");
                appState->Resumed = true;
                break;
            }
            case APP_CMD_PAUSE: {
                ALOGV("onPause()");
                ALOGV("    APP_CMD_PAUSE");
                appState->Resumed = false;
                break;
            }
            case APP_CMD_STOP: {
                ALOGV("onStop()");
                ALOGV("    APP_CMD_STOP");
                break;
            }
            case APP_CMD_DESTROY: {
                ALOGV("onDestroy()");
                ALOGV("    APP_CMD_DESTROY");
                ovrApp_Clear(appState);
                break;
            }
            case APP_CMD_INIT_WINDOW: {
                ALOGV("surfaceCreated()");
                ALOGV("    APP_CMD_INIT_WINDOW");
                break;
            }
            case APP_CMD_TERM_WINDOW: {
                ALOGV("surfaceDestroyed()");
                ALOGV("    APP_CMD_TERM_WINDOW");
                break;
            }
        }
    }

    void UpdateStageBounds(ovrApp *pappState) {
        XrExtent2Df stageBounds = {0};

        XrResult result;
        OXR(result = xrGetReferenceSpaceBoundsRect(
                pappState->Session, XR_REFERENCE_SPACE_TYPE_STAGE, &stageBounds));
        if (result != XR_SUCCESS) {
            ALOGV("Stage bounds query failed: using small defaults");
            stageBounds.width = 1.0f;
            stageBounds.height = 1.0f;

            pappState->CurrentSpace = pappState->FakeStageSpace;
        }

        ALOGV("Stage bounds: width = %f, depth %f", stageBounds.width, stageBounds.height);

        const float halfWidth = stageBounds.width * 0.5f;
        const float halfDepth = stageBounds.height * 0.5f;

        ovrGeometry_Destroy(&pappState->Scene.GroundPlane);
        ovrGeometry_DestroyVAO(&pappState->Scene.GroundPlane);
        ovrGeometry_CreateStagePlane(
                &pappState->Scene.GroundPlane, -halfWidth, -halfDepth, halfWidth, halfDepth);
        ovrGeometry_CreateVAO(&pappState->Scene.GroundPlane);
    }

    ovrApp appState;

    XrInstance ovrApp_GetInstance() {
        return appState.Instance;
    }

    static XrActionSet CreateActionSet(int priority, const char *name, const char *localizedName) {
        XrActionSetCreateInfo asci = {XR_TYPE_ACTION_SET_CREATE_INFO};
        asci.priority = priority;
        strcpy(asci.actionSetName, name);
        strcpy(asci.localizedActionSetName, localizedName);
        XrActionSet actionSet = XR_NULL_HANDLE;
        OXR(xrCreateActionSet(appState.Instance, &asci, &actionSet));
        return actionSet;
    }

    static XrAction CreateAction(
            XrActionSet actionSet,
            XrActionType type,
            const char *actionName,
            const char *localizedName,
            int countSubactionPaths,
            XrPath *subactionPaths) {
        ALOGV("CreateAction %s, %" PRIi32, actionName, countSubactionPaths);

        XrActionCreateInfo aci = {XR_TYPE_ACTION_CREATE_INFO};
        aci.actionType = type;
        if (countSubactionPaths > 0) {
            aci.countSubactionPaths = countSubactionPaths;
            aci.subactionPaths = subactionPaths;
        }
        strcpy(aci.actionName, actionName);
        strcpy(aci.localizedActionName, localizedName ? localizedName : actionName);
        XrAction action = XR_NULL_HANDLE;
        OXR(xrCreateAction(actionSet, &aci, &action));
        return action;
    }

    static XrActionSuggestedBinding
    ActionSuggestedBinding(XrAction action, const char *bindingString) {
        XrActionSuggestedBinding asb;
        asb.action = action;
        XrPath bindingPath;
        OXR(xrStringToPath(appState.Instance, bindingString, &bindingPath));
        asb.binding = bindingPath;
        return asb;
    }

    static XrSpace CreateActionSpace(XrAction poseAction, XrPath subactionPath) {
        XrActionSpaceCreateInfo asci = {XR_TYPE_ACTION_SPACE_CREATE_INFO};
        asci.action = poseAction;
        asci.poseInActionSpace.orientation.w = 1.0f;
        asci.subactionPath = subactionPath;
        XrSpace actionSpace = XR_NULL_HANDLE;
        OXR(xrCreateActionSpace(appState.Session, &asci, &actionSpace));
        return actionSpace;
    }

    static XrActionStateBoolean GetActionStateBoolean(XrAction action) {
        XrActionStateGetInfo getInfo = {XR_TYPE_ACTION_STATE_GET_INFO};
        getInfo.action = action;

        XrActionStateBoolean state = {XR_TYPE_ACTION_STATE_BOOLEAN};

        OXR(xrGetActionStateBoolean(appState.Session, &getInfo, &state));
        return state;
    }

    static XrActionStateFloat GetActionStateFloat(XrAction action) {
        XrActionStateGetInfo getInfo = {XR_TYPE_ACTION_STATE_GET_INFO};
        getInfo.action = action;

        XrActionStateFloat state = {XR_TYPE_ACTION_STATE_FLOAT};

        OXR(xrGetActionStateFloat(appState.Session, &getInfo, &state));
        return state;
    }

    static XrActionStateVector2f GetActionStateVector2(XrAction action) {
        XrActionStateGetInfo getInfo = {XR_TYPE_ACTION_STATE_GET_INFO};
        getInfo.action = action;

        XrActionStateVector2f state = {XR_TYPE_ACTION_STATE_VECTOR2F};

        OXR(xrGetActionStateVector2f(appState.Session, &getInfo, &state));
        return state;
    }

    static bool ActionPoseIsActive(XrAction action, XrPath subactionPath) {
        XrActionStateGetInfo getInfo = {XR_TYPE_ACTION_STATE_GET_INFO};
        getInfo.action = action;
        getInfo.subactionPath = subactionPath;

        XrActionStatePose state = {XR_TYPE_ACTION_STATE_POSE};
        OXR(xrGetActionStatePose(appState.Session, &getInfo, &state));
        return state.isActive != XR_FALSE;
    }

    typedef struct {
        XrSpaceLocation loc;
        XrSpaceVelocity vel;
    } LocVel;

    static LocVel GetSpaceLocVel(XrSpace space, XrTime time) {
        LocVel lv = {{XR_TYPE_SPACE_LOCATION},
                     {XR_TYPE_SPACE_VELOCITY}};
        lv.loc.next = &lv.vel;
        OXR(xrLocateSpace(space, appState.CurrentSpace, time, &lv.loc));
        lv.loc.next = NULL; // pointer no longer valid or necessary
        return lv;
    }

