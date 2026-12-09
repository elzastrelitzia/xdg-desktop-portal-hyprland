#pragma once

#include "wlr-screencopy-unstable-v1.hpp"
#include "hyprland-toplevel-export-v1.hpp"
#include "ext-image-copy-capture-v1.hpp"
#include "ext-image-capture-source-v1.hpp"
#include <cstdint>
#include <hyprutils/memory/UniquePtr.hpp>
#include <hyprutils/memory/WeakPtr.hpp>
#include <sdbus-c++/sdbus-c++.h>
#include "../shared/ScreencopyShared.hpp"
#include <gbm.h>
#include "../shared/Session.hpp"
#include "../dbusDefines.hpp"
#include <chrono>
struct SOutput;

enum sourceTypes {
    MONITOR = 1,
    WINDOW  = 2,
    VIRTUAL = 4,
};

enum frameStatus {
    FRAME_NONE = 0,
    FRAME_QUEUED,
    FRAME_READY,
    FRAME_FAILED,
    FRAME_RENEG,
};

struct pw_context;
struct pw_core;
struct pw_stream;
struct pw_buffer;

struct SBuffer {
    bool           isDMABUF = false;
    uint32_t       w = 0, h = 0, fmt = 0;
    int            planeCount = 0;

    int            fd[4];
    uint32_t       size[4], stride[4], offset[4];

    gbm_bo*        bo = nullptr;

    SP<CCWlBuffer> wlBuffer = nullptr;
    pw_buffer*     pwBuffer = nullptr;
};

class CPipewireConnection;
class CImageCopyCapture;
class CCExtImageCopyCaptureManagerV1;
class CCHyprlandWorkspaceImageCaptureSourceManagerV1;
class CRestoreTokenStore;

class CScreencopyPortal {
  public:
    CScreencopyPortal(SP<CCZwlrScreencopyManagerV1>);
    ~CScreencopyPortal();

    void   appendToplevelExport(SP<CCHyprlandToplevelExportManagerV1>);
    void   appendICC(SP<CCExtImageCopyCaptureManagerV1>);
    void   appendHLWorkspace(SP<CCHyprlandWorkspaceImageCaptureSourceManagerV1>);

    dbUasv onCreateSession(sdbus::ObjectPath requestHandle, sdbus::ObjectPath sessionHandle, std::string appID, std::unordered_map<std::string, sdbus::Variant> opts);
    dbUasv onSelectSources(sdbus::ObjectPath requestHandle, sdbus::ObjectPath sessionHandle, std::string appID, std::unordered_map<std::string, sdbus::Variant> opts);
    dbUasv onStart(sdbus::ObjectPath requestHandle, sdbus::ObjectPath sessionHandle, std::string appID, std::string parentWindow,
                   std::unordered_map<std::string, sdbus::Variant> opts);

    struct SSession {
        std::string                               appid;
        sdbus::ObjectPath                         requestHandle, sessionHandle;
        uint32_t                                  cursorMode  = HIDDEN;
        uint32_t                                  persistMode = 0;

        std::unique_ptr<SDBusRequest>             request;
        std::unique_ptr<SDBusSession>             session;
        SSelectionData                            selection;
        Hyprutils::Memory::CWeakPointer<SSession> self;

        void                                      startCopy();
        void                                      initCallbacks();
        bool                                      setupCursorMetadata();
        void                                      teardownCursorMetadata();
        bool                                      initWorkspaceCapture();
        void                                      updateWorkspaceConstraints();
        void                                      startWorkspaceCopy();
        void                                      stopCapture();

        struct {
            bool                                  active              = false;
            SP<CCZwlrScreencopyFrameV1>           frameCallback       = nullptr;
            SP<CCHyprlandToplevelExportFrameV1>   windowFrameCallback = nullptr;
            SP<CImageCopyCapture>                 icc;
            std::vector<uint64_t>                 iccModifiers;
            bool                                  iccConstraintsChanged = false;
            bool                                  iccRenegotiating      = false;
            std::chrono::steady_clock::time_point iccBufferWaitStarted  = {};
            bool                                  started               = false;
            bool                                  frameTimerPending     = false;
            uint64_t                              frameTimerGeneration  = 0;
            frameStatus                           status                = FRAME_NONE;
            uint64_t                              tvSec                 = 0;
            uint32_t                              tvNsec                = 0;
            uint64_t                              tvTimestampNs         = 0;
            uint32_t                              nodeID                = SPA_ID_INVALID;
            uint64_t                              pipewireSerial        = 0;
            uint32_t                              framerate             = 60;
            wl_output_transform                   transform             = WL_OUTPUT_TRANSFORM_NORMAL;
            std::chrono::system_clock::time_point begunFrame            = std::chrono::system_clock::now();
            uint32_t                              copyRetries           = 0;

            struct {
                uint32_t w = 0, h = 0, size = 0, stride = 0, fmt = 0;
            } frameInfoSHM;

            struct {
                uint32_t w = 0, h = 0, fmt = 0;
            } frameInfoDMA;

            struct {
                uint32_t x = 0, y = 0, w = 0, h = 0;
            } damage[4];
            uint32_t damageCount = 0;
        } sharingData;

        // cursor_mode METADATA: the pointer is followed with one ext-image-copy-capture cursor session per
        // output, and its position relative to the shared area is attached to every buffer as SPA_META_Cursor.
        struct SCursorMeta {
            struct SOutputCursor {
                const SOutput*                           output = nullptr;
                SP<CCExtImageCaptureSourceV1>            source;
                SP<CCExtImageCopyCaptureCursorSessionV1> session;
                bool                                     positionValid = false;
                int32_t                                  x = 0, y = 0;
            };
            std::vector<std::unique_ptr<SOutputCursor>> outputs;

            // the shared area in global logical coordinates
            bool     areaValid = false;
            double   areaX = 0, areaY = 0, areaW = 0, areaH = 0;

            // window shares: the area follows the window, looked up through Hyprland's IPC
            uint64_t                              windowAddress = 0;
            std::chrono::steady_clock::time_point windowQueried;
            void                                  refreshWindowArea(bool force);

            // pointer position relative to the area's top-left, in logical px; false if outside
            bool pointerInArea(double& x, double& y) const;
        } cursorMeta;

        void onCloseRequest(sdbus::MethodCall&);
        void onCloseSession(sdbus::MethodCall&);
    };

    void                                 startFrameCopy(SSession* pSession);
    void                                 queueNextShareFrame(SSession* pSession);
    bool                                 hasToplevelCapabilities();
    bool                                 hasWorkspaceCapabilities();
    void                                 onToplevelClosed(SP<CCZwlrForeignToplevelHandleV1> handle);
    void                                 onOutputRemoved(const std::string& name);

    std::unique_ptr<CPipewireConnection> m_pPipewire;

  private:
    std::unique_ptr<sdbus::IObject>                          m_pObject;
    Hyprutils::Memory::CUniquePointer<CRestoreTokenStore>    m_pRestoreTokens;

    std::vector<Hyprutils::Memory::CUniquePointer<SSession>> m_vSessions;

    SSession*                                                getSession(sdbus::ObjectPath& path);
    bool                                                     startSharing(SSession* pSession);

    struct {
        SP<CCZwlrScreencopyManagerV1>                      screencopy      = nullptr;
        SP<CCHyprlandToplevelExportManagerV1>              toplevel        = nullptr;
        SP<CCExtImageCopyCaptureManagerV1>                 icc             = nullptr;
        SP<CCHyprlandWorkspaceImageCaptureSourceManagerV1> workspaceSource = nullptr;
    } m_sState;

    const sdbus::InterfaceName INTERFACE_NAME = sdbus::InterfaceName{"org.freedesktop.impl.portal.ScreenCast"};
    const sdbus::ObjectPath    OBJECT_PATH    = sdbus::ObjectPath{"/org/freedesktop/portal/desktop"};

    friend struct SSession;
};

class CPipewireConnection {
  public:
    CPipewireConnection();
    ~CPipewireConnection();

    bool good();
    bool ensureConnected();
    void onCoreError(uint32_t id, int res, const char* message);

    bool createStream(CScreencopyPortal::SSession* pSession);
    void destroyStream(CScreencopyPortal::SSession* pSession);

    void enqueue(CScreencopyPortal::SSession* pSession);
    void dequeue(CScreencopyPortal::SSession* pSession);

    struct SPWStream {
        CScreencopyPortal::SSession*          pSession    = nullptr;
        pw_stream*                            stream      = nullptr;
        bool                                  streamState = false;
        spa_hook                              streamListener;
        SBuffer*                              currentPWBuffer = nullptr;
        spa_video_info_raw                    pwVideoInfo;
        uint32_t                              seq                = 0;
        bool                                  isDMA              = false;
        uint32_t                              dmaBufRetries      = 0;
        bool                                  dmaBufFailed       = false;
        bool                                  bufferRetryPending = false;
        uint64_t                              bufferGeneration   = 0;

        std::vector<std::unique_ptr<SBuffer>> buffers;
    };

    std::unique_ptr<SBuffer> createBuffer(SPWStream* pStream, bool dmabuf);
    SPWStream*               streamFromSession(CScreencopyPortal::SSession* pSession);
    void                     removeSessionFrameCallbacks(CScreencopyPortal::SSession* pSession);
    uint32_t                 buildFormatsFor(spa_pod_builder* b[2], const spa_pod* params[2], SPWStream* stream);
    void                     updateStreamParam(SPWStream* pStream);

  private:
    std::vector<std::unique_ptr<SPWStream>> m_vStreams;

    bool                                    buildModListFor(SPWStream* stream, uint32_t drmFmt, uint64_t** mods, uint32_t* modCount);
    bool                                    connectCore();

    pw_context*                             m_pContext     = nullptr;
    pw_core*                                m_pCore        = nullptr;
    spa_hook                                m_coreListener = {};
    bool                                    m_disconnected = false;
};
