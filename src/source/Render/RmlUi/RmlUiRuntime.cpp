#include "stdafx.h"
#include "Core/Input/SyntheticInput.h"
#include "RmlUiRuntime.h"
#include "RmlUiRenderInterface.h"
#include "RmlUiSystemInterface.h"
#include "Render/RmlUi/RmlAdditiveFillDecorator.h"
#include "Render/RmlUi/RmlAdditiveImageDecorator.h"
#include "Render/RmlUi/RmlAdditiveMeshElement.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/FileInterface.h>
#include <RmlUi_Platform_SDL.h> // ThirdParty/RmlUi/Backends -- see the CMakeLists.txt addition
#include "Render/Renderer/MuRenderer.h"
#include "Core/Utilities/FrameProfiler.h"
#include "Core/Platform/BundledFonts.h"
#ifdef __EMSCRIPTEN__
#include "Core/Utilities/FirstOpenTiming.h"
#endif

namespace
{
    bool IsTextEntry(const Rml::Element* element)
    {
        const Rml::String& tag = element->GetTagName();
        return tag == "input" || tag == "textarea";
    }

    // A control that handles keys itself while focused (a slider's arrows): markup marks it with
    // data-takes-keys.
    bool TakesKeys(const Rml::Element* element)
    {
        return IsTextEntry(element) || element->HasAttribute("data-takes-keys");
    }

    // A field a click types in: a text or password <input> or a <textarea>, neither disabled nor
    // read-only. Other inputs (a checkbox, a slider) take no text.
    bool IsTypingField(const Rml::Element* element)
    {
        if (element->HasAttribute("disabled") || element->HasAttribute("readonly"))
            return false;
        if (element->GetTagName() == "textarea")
            return true;
        if (element->GetTagName() != "input")
            return false;
        const Rml::String type = element->GetAttribute<Rml::String>("type", "text");
        return type == "text" || type == "password";
    }
}

// SetDensityIndependentPixelRatio() sets an absolute ratio, so re-applying it on every resize
// cannot drift.
void RmlUiRuntime::ApplyScale(std::span<Rml::Context* const> contexts, const RmlUiRuntimeHooks& hooks)
{
    for (Rml::Context* context : contexts)
    {
        if (!context)
            continue;
        const Rml::Vector2i size = context->GetDimensions();
        context->SetDensityIndependentPixelRatio(hooks.dpRatio ? hooks.dpRatio(size.x, size.y) : 1.f);
        if (hooks.afterScale)
            hooks.afterScale(context);
    }
}

void RmlUiRuntime::RefreshScale()
{
    Rml::Context* const contexts[] = {m_Context, m_DebugContext};
    ApplyScale(contexts, m_Hooks);
}

void RmlUiRuntime::AfterUpdate(Rml::Context* context)
{
    if (m_Hooks.afterUpdate)
        m_Hooks.afterUpdate(context);
}

RmlUiRuntime& RmlUiRuntime::Instance()
{
    static RmlUiRuntime instance;
    return instance;
}

RmlUiRuntime::~RmlUiRuntime()
{
    Destroy();
}

namespace
{
// RmlUi is up and the late fonts (Noto Sans TC, Nanum Gothic) are among its faces.
bool g_rmlFontsUp = false;
bool g_lateFontsLoaded = false;

void LoadLateFontFaces()
{
    if (g_lateFontsLoaded || !LateFallbackFontsReady())
        return;
    Rml::LoadFontFace(kNotoSansTcFont.regular, true);
    Rml::LoadFontFace(kNotoSansTcFont.bold);
    Rml::LoadFontFace(kNanumGothicFont.regular, true);
    g_lateFontsLoaded = true;
}

void LoadBundledFonts()
{
    // Reuses the same bundled fonts this engine already ships for its portable text shim
    // (fonts/LiberationSans-*.ttf, copied next to the exe by the same asset-copy step as
    // everything else under src/bin/). fallback_face supplies missing glyphs for a loaded
    // family; selecting an unavailable family still needs the UI layer's font-token fallback.
    Rml::LoadFontFace("fonts/LiberationSans-Regular.ttf", true);
    Rml::LoadFontFace("fonts/LiberationSans-Bold.ttf");

    // Second, the CJK faces as fallback faces after Liberation Sans: Hangul the chosen face lacks
    // (text the game data still carries in Korean, such as the lucky item menu or the credits)
    // draws from them instead of as boxes, as the native text renderer drew it. Noto Sans TC goes
    // first so Traditional Chinese keeps its own glyphs and punctuation, as in the native text
    // renderer's fallback order. No window names them as its family: in the browser they come
    // after the start (BundledFonts.h IsLateFallbackFont, RmlUiLoadLateFonts), and RmlUi draws no
    // text for a family it doesn't have.
    g_lateFontsLoaded = false;
    LoadLateFontFaces();

    // Third, explicitly-named face -- already bundled for the legacy GDI text shim's own font
    // picker (BundledFonts.h) but never previously registered with RmlUi. Loaded for its Unicode
    // symbol coverage: the modern theme's login/char-select icon buttons (base.rcss's
    // .btn-icon-label) use glyphs like U+2261/U+2726/U+2699/U+21C4/U+2715 that Liberation Sans and
    // NanumGothic mostly don't have, but DejaVu Sans does.
    Rml::LoadFontFace("fonts/DejaVuSans.ttf");
    Rml::LoadFontFace("fonts/DejaVuSans-Bold.ttf");

    // The native fixed-width face (kBundledFixedFont, BundledFonts.h), for text the original drew
    // with g_hFixFont -- the character list's server messages (server_msg.rcss).
    Rml::LoadFontFace("fonts/Cousine-Regular.ttf");
    g_rmlFontsUp = true;
}
} // namespace

void RmlUiLoadLateFonts()
{
    if (g_rmlFontsUp)
        LoadLateFontFaces();
}

void RmlUiRuntime::Create(int windowWidth, int windowHeight)
{
    if (m_Context) return;

    auto* device = static_cast<SDL_GPUDevice*>(mu::GetRenderer().GetDevice());
    auto* window = mu::GetRenderer().GetWindow();
    if (!device || !window)
    {
        // Matches GetDevice()/GetWindow()'s own "not initialized" nullptr contract -- Create()
        // must run after the SDL_GPU renderer's Init().
        return;
    }

    m_RenderInterface = std::make_unique<RmlUiRenderInterface>(device, window);
    m_RenderInterface->SetTextureSourceResolver(m_Hooks.resolveTexture);
    m_RenderInterface->SetTextureFileResolver(m_Hooks.resolveTextureFile);
    m_RenderInterface->SetTextureImageChange(m_Hooks.textureImageChange);
    m_SystemInterface = std::make_unique<RmlUiSystemInterface>(window);
    if (m_Hooks.createFileInterface)
        m_FileInterface = m_Hooks.createFileInterface();

    Rml::SetRenderInterface(m_RenderInterface.get());
    Rml::SetSystemInterface(m_SystemInterface.get());
    if (m_FileInterface)
        Rml::SetFileInterface(m_FileInterface.get());

    if (!Rml::Initialise())
    {
        if (m_FileInterface)
            Rml::SetFileInterface(nullptr);
        m_FileInterface.reset();
        m_RenderInterface.reset();
        m_SystemInterface.reset();
        return;
    }

    // See m_TextInputMethodEditor's own header comment -- installs RmlUi's own vendored SDL IME
    // bridge globally, once, for the lifetime of this runtime. Must run after Rml::Initialise()
    // (matches every vendored sample backend's own ordering).
    m_TextInputMethodEditor = std::make_unique<TextInputMethodEditor_SDL>();
    Rml::SetTextInputHandler(m_TextInputMethodEditor.get());

    Render::RmlUi::RegisterAdditiveFillDecorator();
    Render::RmlUi::RegisterAdditiveImageDecorator();
    Render::RmlUi::RegisterAdditiveMeshElement();

    LoadBundledFonts();

    m_Context = Rml::CreateContext("main", Rml::Vector2i(windowWidth, windowHeight));
    // Every window keeps its document loaded and hidden; only the shown ones need a per-frame update.
    if (m_Context)
        m_Context->SetSkipHiddenDocuments(true);
#ifdef __EMSCRIPTEN__
    // The browser build: styles under `@media (theme: web)` apply (a phone's screen is far wider
    // than the original's 4:3, so its full-screen images keep their shape there).
    if (m_Context)
        m_Context->ActivateTheme("web", true);
#endif
    m_DebugContext = Rml::CreateContext("debug", Rml::Vector2i(windowWidth, windowHeight));
    if (m_DebugContext)
        m_DebugContext->SetSkipHiddenDocuments(true);

    RefreshScale();

    // Renders once per frame, after this frame's game content is recorded onto the command
    // buffer but before it's submitted -- see SetPreSubmitCallback's own comment (MuRenderer.h)
    // for why this exact seam is required. A single choke point every scene renders through
    // uniformly, including Webzen.
    mu::GetRenderer().SetPreSubmitCallback([]() { RmlUiRuntime::Instance().RenderFrame(); });

    // Register as the active UI input consumer (UiInputRouter.h) -- Winmain.cpp's event pump and
    // gameplay's mouse-gating checks (Selection.cpp, ZzzInterface.cpp) go through the router, not
    // this concrete type, from this point on.
    Core::Input::SetUiInputConsumer(this);
    if (m_Hooks.afterCreate)
        m_Hooks.afterCreate();
}

void RmlUiRuntime::Destroy()
{
    if (!m_Context) return;

    if (m_Hooks.beforeDestroy)
        m_Hooks.beforeDestroy();
    Core::Input::Synthetic::CancelDelivery();
    Core::Input::SetUiInputConsumer(nullptr);
    m_TouchScroll.Reset();
    mu::GetRenderer().SetPreSubmitCallback(nullptr);

    // Clears RmlUi's global registration before Shutdown() tears down contexts/documents/elements
    // -- matches the vendored Win32 backends' own teardown guard (RmlUi_Backend_Win32_*.cpp:
    // "if (Rml::GetTextInputHandler() == &data->text_input_method_editor) SetTextInputHandler
    // (nullptr)"). A live WidgetTextInputContext already holds its own captured handler pointer
    // from focus time, not a live lookup, so this alone doesn't protect m_TextInputMethodEditor
    // from being called during Shutdown() -- it must still stay alive until after that call
    // returns (see below), same as m_RenderInterface/m_SystemInterface.
    Rml::SetTextInputHandler(nullptr);

    // Rml::Shutdown() releases every context it owns, including m_Context -- do not call
    // Rml::RemoveContext/delete it separately first. It also releases every outstanding
    // compiled-geometry/texture handle via RmlUiRenderInterface, which must still be able to
    // reach a live SDL_GPUDevice/RenderInterface_SDL_GPU while that happens -- do not reset
    // m_RenderInterface before this call.
    Rml::Shutdown();
    g_rmlFontsUp = false;
    m_Context = nullptr;
    m_DebugContext = nullptr;

    // Per RenderInterface.h/SystemInterface.h's own contract: the application must keep these
    // alive until after Rml::Shutdown() and destroy them itself afterward -- RmlUi never takes
    // ownership. Same contract applies to m_TextInputMethodEditor (TextInputHandler.h has no
    // explicit statement of this, but WidgetTextInputContext's teardown path calls back into it
    // during element/document destruction, i.e. during the Shutdown() call above).
    m_RenderInterface.reset();
    m_SystemInterface.reset();
    m_FileInterface.reset();
    m_TextInputMethodEditor.reset();
}

void RmlUiRuntime::OnResize(int windowWidth, int windowHeight)
{
    if (!m_Context) return;
    for (Rml::Context* context : {m_Context, m_DebugContext})
    {
        if (context)
            context->SetDimensions(Rml::Vector2i(windowWidth, windowHeight));
    }
    RefreshScale();
}

void RmlUiRuntime::Update()
{
    if (!m_Context) return;
    {
        FRAME_PROFILE(RmlUiUpdate);
        if (m_Hooks.beforeUpdate)
            m_Hooks.beforeUpdate();
        ReleaseStrandedFieldFocus();
#ifdef __EMSCRIPTEN__
        const bool timed = Core::FirstOpenTiming::Active();
        const double updateStartedAt = timed ? Core::FirstOpenTiming::NowMs() : 0.0;
#endif
        m_Context->Update();
#ifdef __EMSCRIPTEN__
        if (timed)
            Core::FirstOpenTiming::AddRmlUpdate(Core::FirstOpenTiming::NowMs() - updateStartedAt);
#endif
        AfterUpdate(m_Context);
    }
    if (m_DebugContext)
    {
        FRAME_PROFILE(Overlay);
        m_DebugContext->Update();
        AfterUpdate(m_DebugContext);
    }
}

void RmlUiRuntime::ReleaseStrandedFieldFocus()
{
    // Every document remembers the element it last had focused, and keeps remembering it after
    // the focus moves to another document. ElementDocument::Hide() then hands the focus back to the
    // most recently focused document's remembered element (Context::UnfocusDocument) -- which, if
    // that was a text field, silently re-activates typing into it and suspends every hotkey
    // (CManager::UpdateKeyEvent). Hiding ANY document does this, not just the focused one.
    //
    // Blur() on an element that isn't the focus only unlinks it from its parent, so the document
    // falls back to remembering that parent instead.
    Rml::Element* focused = m_Context->GetFocusElement();

    // Nothing takes typing the player can't see.
    if (focused != nullptr && IsTextEntry(focused) && !focused->IsVisible(true))
    {
        focused->Blur();
        focused = m_Context->GetFocusElement();
    }

    for (int i = 0; i < m_Context->GetNumDocuments(); ++i)
    {
        Rml::ElementDocument* document = m_Context->GetDocument(i);
        Rml::Element* remembered = document->GetFocusLeafNode();
        if (remembered != focused && remembered != document && IsTextEntry(remembered))
            remembered->Blur();
    }
}

bool RmlUiRuntime::ProcessSdlEvent(SDL_Event& event, SDL_Window* window)
{
    if (!m_Context) return true; // nothing to consume it -- let it fall through

    // Mouse button down/up are handled directly here instead of delegating to
    // RmlSDL::InputEventHandler, which also calls SDL_CaptureMouse(true/false) on every button
    // press/release (RmlUi_Platform_SDL.cpp) -- correct for a sample app that owns the whole
    // window, but a real bug in this engine: it has its own cursor rendering and mouse-clip
    // handling (Winmain.cpp's UpdateCursorClip()) that was never built to expect SDL's capture
    // mode being toggled externally, and every mouse click in the game (not just clicks on
    // RmlUi elements) passes through this function. Still reuses RmlSDL::ConvertMouseButton/
    // GetKeyModifierState (pure, side-effect-free helpers) for the actual button index/modifier
    // mapping.
    // A press or a Tab can move the focus between documents; unlink the field it leaves at once,
    // before this frame's game update can hide a document (ReleaseStrandedFieldFocus()).
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN)
    {
        const bool propagates =
            m_Context->ProcessMouseButtonDown(RmlSDL::ConvertMouseButton(event.button.button), RmlSDL::GetKeyModifierState());
        // RmlUi moves the focus only to an element under the pointer, so a press in the game world
        // would leave a control that takes keys focused, and the game's keys with it.
        Rml::Element* focused = m_Context->GetFocusElement();
        if (propagates && focused != nullptr && !IsTextEntry(focused) && TakesKeys(focused))
            focused->Blur();
        ReleaseStrandedFieldFocus();
        return propagates;
    }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_UP)
        return m_Context->ProcessMouseButtonUp(RmlSDL::ConvertMouseButton(event.button.button), RmlSDL::GetKeyModifierState());

    // Mouse motion is also handled directly rather than through RmlSDL::InputEventHandler, which
    // multiplies the raw event coordinates by SDL_GetWindowPixelDensity() before forwarding them
    // -- correct for a backend whose Context was created in DPI-independent "points" and needs
    // converting up to real pixels, but this engine's own HandleMouseMotion() (Winmain.cpp)
    // applies no such scaling, and RmlUiRuntime::Create() built the Context directly from real
    // window pixel dimensions. Multiplying by density on top of that would double-apply any
    // non-1.0 scaling. Feed the same raw coordinates HandleMouseMotion() sees.
    if (event.type == SDL_EVENT_MOUSE_MOTION)
        return m_Context->ProcessMouseMove(static_cast<int>(event.motion.x), static_cast<int>(event.motion.y), RmlSDL::GetKeyModifierState());

    const bool propagates = RmlSDL::InputEventHandler(m_Context, window, event);
    if (event.type == SDL_EVENT_KEY_DOWN)
        ReleaseStrandedFieldFocus();
    return propagates;
}

void RmlUiRuntime::CancelSyntheticMousePress(unsigned char button, SDL_Window* window)
{
    if (!m_Context || button != SDL_BUTTON_LEFT)
        return; // RmlUi retains an active chain only for the primary button.
    // MouseLeave clears hover before Up, so vendored Context cannot dispatch
    // Mouseup/Click on the pressed element, but still clears its active chain.
    m_Context->ProcessMouseLeave();
    m_Context->ProcessMouseButtonUp(0, RmlSDL::GetKeyModifierState());
    if (window && SDL_GetMouseFocus() == window)
    {
        float x = 0.0f, y = 0.0f;
        SDL_GetMouseState(&x, &y);
        m_Context->ProcessMouseMove(static_cast<int>(x), static_cast<int>(y), RmlSDL::GetKeyModifierState());
    }
}

#ifdef __EMSCRIPTEN__
void RmlUiRuntime::RefreshMouseHover()
{
    if (!m_Context || SDL_GetMouseFocus() == nullptr)
        return;
    float x = 0.0f, y = 0.0f;
    SDL_GetMouseState(&x, &y);
    m_Context->ProcessMouseMove(static_cast<int>(x), static_cast<int>(y), RmlSDL::GetKeyModifierState());
}
#endif

bool RmlUiRuntime::BeginTouchScroll(float x, float y)
{
    return m_TouchScroll.Begin(m_Context, {x, y});
}

void RmlUiRuntime::MoveTouchScroll(float fromX, float fromY, float toX, float toY)
{
    m_TouchScroll.Move({fromX, fromY}, {toX, toY});
}

void RmlUiRuntime::EndTouchScroll(float x, float y, float velocityX, float velocityY)
{
    m_TouchScroll.End({x, y}, {velocityX, velocityY});
}

bool RmlUiRuntime::StopTouchScrollGlide()
{
    return m_TouchScroll.StopGlide();
}

bool RmlUiRuntime::ScrollsAt(float x, float y) const
{
    return Render::RmlUi::ScrollsVerticallyAt(m_Context, {x, y});
}

bool RmlUiRuntime::ScrollsFurtherAt(float x, float y, bool down) const
{
    return Render::RmlUi::ScrollsFurtherAt(m_Context, {x, y}, down);
}

bool RmlUiRuntime::IsMouseOverUI() const
{
    return m_Context && m_Context->IsMouseInteracting();
}

bool RmlUiRuntime::IsUiAt(float x, float y) const
{
    Rml::Element* hit = m_Context ? m_Context->GetElementAtPoint({x, y}) : nullptr;
    return hit != nullptr && hit != m_Context->GetRootElement();
}

Rml::Element* RmlUiRuntime::GetFocusedTextField() const
{
    if (!m_SystemInterface || !m_SystemInterface->IsTextInputActive())
        return nullptr;

    // The flag above is a latch, set by ActivateKeyboard/DeactivateKeyboard, and RmlUi can drop a
    // focused element WITHOUT a matching Blur: Context::UnloadDocument() and
    // Context::OnElementDetach() both clear Context::focus by assignment, and ~WidgetTextInput()
    // doesn't deactivate either. The latch then outlives the field that set it, and since
    // CManager::UpdateKeyEvent() treats it as "the user is typing, suspend every window's keys,"
    // a stale one silently kills every hotkey for the rest of the session.
    //
    // So confirm it against the live focus. Only a text-entry widget ever activates the keyboard,
    // so requiring the focused element to still be one cannot produce a false negative. A field
    // in a hidden document takes no typing either, so hiding a window releases the keys at once,
    // whether or not its hide path blurred the field.
    Rml::Element* focused = m_Context ? m_Context->GetFocusElement() : nullptr;
    if (!focused || !IsTextEntry(focused) || !focused->IsVisible(true))
        return nullptr;
    return focused;
}

Rml::Element* RmlUiRuntime::GetTextFieldAt(float x, float y) const
{
    // The point hits the field's own text or caret: the field is the first such ancestor.
    Rml::Element* element = m_Context ? m_Context->GetElementAtPoint({x, y}) : nullptr;
    for (; element != nullptr; element = element->GetParentNode())
    {
        if (IsTypingField(element))
            return element;
    }
    return nullptr;
}

bool RmlUiRuntime::IsTextInputActive() const
{
    return GetFocusedTextField() != nullptr;
}

Rml::ElementDocument* RmlUiRuntime::GetTypingDocument() const
{
    Rml::Element* field = GetFocusedTextField();
    return field ? field->GetOwnerDocument() : nullptr;
}

Rml::ElementDocument* RmlUiRuntime::GetKeyOwningDocument() const
{
    if (Rml::ElementDocument* typing = GetTypingDocument())
        return typing;
    Rml::Element* focused = m_Context ? m_Context->GetFocusElement() : nullptr;
    if (!focused || IsTextEntry(focused) || !TakesKeys(focused) || !focused->IsVisible(true))
        return nullptr;
    return focused->GetOwnerDocument();
}

void RmlUiRuntime::ProcessTextEditing(const SDL_Event& event)
{
    if (m_TextInputMethodEditor)
        m_TextInputMethodEditor->HandleEdit(event.edit);
}

void RmlUiRuntime::Render()
{
    if (!m_Context) return;

    // Pulls the current frame's still-open command buffer + swapchain texture straight from the
    // renderer -- valid here because SetPreSubmitCallback (see Create() above) only ever invokes
    // this before the frame's command buffer is submitted. RenderInterface_SDL_GPU::BeginFrame
    // starts its own render pass on that same buffer/texture (so it composites on top of
    // everything already recorded, not into a separate image), Context::Render() records RmlUi's
    // draws into it via the base class's own compile/replay pipeline, and EndFrame() closes that
    // render pass. SDL_GPU pipelines carry their own state per draw, so there's no global
    // renderer state to save/restore around this.
    const mu::FrameGpuContext ctx = mu::GetRenderer().GetFrameGpuContext();
    if (!ctx.commandBuffer || !ctx.swapchainTexture) return;

    {
        FRAME_PROFILE(RmlUiRender);
        m_RenderInterface->BeginFrame(ctx.commandBuffer, ctx.swapchainTexture, ctx.width, ctx.height, ctx.drawable);
#ifdef __EMSCRIPTEN__
        const bool timed = Core::FirstOpenTiming::Active();
        const double renderStartedAt = timed ? Core::FirstOpenTiming::NowMs() : 0.0;
#endif
        m_Context->Render();
#ifdef __EMSCRIPTEN__
        if (timed)
            Core::FirstOpenTiming::AddRmlRender(Core::FirstOpenTiming::NowMs() - renderStartedAt);
#endif
    }
    if (m_DebugContext)
    {
        FRAME_PROFILE(Overlay);
        m_DebugContext->Render();
    }
    FRAME_PROFILE(RmlUiRender);
    m_RenderInterface->EndFrame();
}

void RmlUiRuntime::RenderFrame()
{
#ifdef __EMSCRIPTEN__
    if (m_Hooks.beforeFrame)
        m_Hooks.beforeFrame();
#endif
    Update();
    Render();
#ifdef __EMSCRIPTEN__
    if (m_Hooks.afterFrame)
        m_Hooks.afterFrame();
#endif
}
