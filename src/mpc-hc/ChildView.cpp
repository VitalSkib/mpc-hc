/*
 * (C) 2003-2006 Gabest
 * (C) 2006-2015 see Authors.txt
 *
 * This file is part of MPC-HC.
 *
 * MPC-HC is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 *
 * MPC-HC is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "stdafx.h"
#include "NativeResizeTiming.h"
#include "mplayerc.h"
#include "ChildView.h"
#include "MainFrm.h"
#include "CMPCTheme.h"
#include "CMPCThemeUtil.h"
#include "ColorProfileUtil.h"
#include "PathUtils.h"
#ifdef MPC_EXPERIMENTAL_GEOMETRY_DIAGNOSTICS
#include "../DSUtil/GeometryDiagnostics.h"
#endif

CChildView::CChildView(CMainFrame* pMainFrame)
    : CMouseWndWithArtView(pMainFrame)
    , m_bSwitchingFullscreen(false)
    , m_bFirstMedia(true)
{
#ifdef MPC_EXPERIMENTAL_NATIVE_DECORATION
    m_nativeHeader.customIcon = [this](Gdiplus::Graphics& graphics, const CRect& rect, LPCWSTR name, bool hot) {
        return m_pMainFrame->ToolBar().DrawThemeIcon(graphics, rect, name, hot);
    };
    m_nativeHeader.titleTarget = nullptr; // The visible header owns title hover and mouse input.
    m_nativeHeader.semiboldTitle = AfxGetApp()->GetProfileInt(L"Settings", L"FluentTitleSemibold", 1) != 0;
    m_nativeHeader.frameTarget = m_pMainFrame;
    m_nativeHeader.frameHitTest = [this](CPoint point) -> LRESULT {
        if (m_pMainFrame->IsFullScreenMode()) return HTCLIENT;
        if (!m_pMainFrame->IsZoomed()) {
            const LPARAM position=MAKELPARAM(point.x,point.y);
            const LRESULT frame=m_pMainFrame->SendMessage(WM_NCHITTEST,0,position);
            if (NativeHeaderInput::Resize(frame)) return frame;
            // Minimal's client-side resize band is defined by the stock view.
            const LRESULT view=OnNcHitTest(point);
            if (NativeHeaderInput::Resize(view)) return view;
        }
        return HTCAPTION;
    };
    m_nativeHeader.windowCommand = [this](int button) {
        if (button == 0) m_pMainFrame->PostMessage(WM_SYSCOMMAND, SC_MINIMIZE);
        else if (button == 1) {
            if (m_pMainFrame->IsFullScreenMode()) m_pMainFrame->PostMessage(WM_COMMAND, ID_VIEW_FULLSCREEN);
            else m_pMainFrame->PostMessage(WM_SYSCOMMAND, m_pMainFrame->IsZoomed() ? SC_RESTORE : SC_MAXIMIZE);
        } else if (button == 2) m_pMainFrame->PostMessage(WM_CLOSE);
    };
#endif
#ifdef MPC_EXPERIMENTAL_ALPHA_OVERLAY
    m_fluentProbe.timeClick = [this](bool right, CPoint point) {
        if (right) m_pMainFrame->m_wndStatusBar.ShowTimerOptionsMenu(this, point);
        else m_pMainFrame->m_wndStatusBar.ToggleOverlayTime();
        UpdateFluentControls();
    };
    m_fluentProbe.invokeButton = [this](UINT id, const CRect& anchor, bool right) {
        m_pMainFrame->ToolBar().InvokeOverlayButton(id, anchor, right);
    };
    m_fluentProbe.volumeActive = [this]() {
        auto& volume = m_pMainFrame->ToolBar().m_volctrl;
        return volume.OverlayDragging() && ::GetCapture() == volume.GetSafeHwnd();
    };
    m_fluentProbe.volumeMouse = [this](UINT message, WPARAM flags, double fraction) {
        const bool dragging = m_pMainFrame->ToolBar().m_volctrl.ForwardOverlayMouse(message, flags, fraction);
        UpdateFluentControls();
        return dragging;
    };
    m_fluentProbe.seekActive = [this]() { return m_pMainFrame->SeekBar().DraggingThumb(); };
    m_fluentProbe.seekMouse = [this](UINT message, WPARAM flags, double fraction) {
        return m_pMainFrame->SeekBar().ForwardOverlayMouse(message, flags, fraction);
    };
#endif
    GetEventd().Connect(m_eventc, {
        MpcEvent::SWITCHING_TO_FULLSCREEN,
        MpcEvent::SWITCHED_TO_FULLSCREEN,
        MpcEvent::SWITCHING_FROM_FULLSCREEN,
        MpcEvent::SWITCHED_FROM_FULLSCREEN,
        MpcEvent::MEDIA_LOADED,
    }, std::bind(&CChildView::EventCallback, this, std::placeholders::_1));
}

CChildView::~CChildView()
{
}

#ifdef MPC_EXPERIMENTAL_GEOMETRY_DIAGNOSTICS
void CChildView::TraceGeometry(const char* tag)
{
    GeometryDiagnostics::Record(tag, m_hWnd);
    GeometryDiagnostics::Record("ui.video-target", m_pMainFrame->m_pVideoWnd ? m_pMainFrame->m_pVideoWnd->GetSafeHwnd() : nullptr);
    GeometryDiagnostics::Record("ui.toolbar", m_pMainFrame->ToolBar().GetSafeHwnd());
    GeometryDiagnostics::Record("ui.seekbar", m_pMainFrame->SeekBar().GetSafeHwnd());
    GeometryDiagnostics::Record("ui.info", m_pMainFrame->m_wndInfoBar.GetSafeHwnd());
    GeometryDiagnostics::Record("ui.stats", m_pMainFrame->m_wndStatsBar.GetSafeHwnd());
    GeometryDiagnostics::Record("ui.status", m_pMainFrame->m_wndStatusBar.GetSafeHwnd());
    GeometryDiagnostics::Record("ui.playlist", m_pMainFrame->PlaylistBar().GetSafeHwnd());
    if (m_pMainFrame->PlaylistBar().GetSafeHwnd())
        GeometryDiagnostics::Record("ui.playlist-dock", ::GetParent(m_pMainFrame->PlaylistBar().m_hWnd));
}
#endif

void CChildView::EventCallback(MpcEvent ev)
{
    switch (ev) {
        case MpcEvent::SWITCHING_TO_FULLSCREEN:
        case MpcEvent::SWITCHING_FROM_FULLSCREEN:
            m_bSwitchingFullscreen = true;
            break;
        case MpcEvent::SWITCHED_TO_FULLSCREEN:
        case MpcEvent::SWITCHED_FROM_FULLSCREEN:
            m_bSwitchingFullscreen = false;
            break;
        case MpcEvent::MEDIA_LOADED:
            m_bFirstMedia = false;
            break;
        default:
            ASSERT(FALSE);
    }
#ifdef MPC_EXPERIMENTAL_NATIVE_DECORATION
    UpdateNativeDecoration();
#endif
#ifdef MPC_EXPERIMENTAL_GEOMETRY_DIAGNOSTICS
    char tag[64] = {};
    _snprintf_s(tag, sizeof(tag), _TRUNCATE, "ui.event.%u", static_cast<unsigned>(ev));
    TraceGeometry(tag);
#endif
}

BOOL CChildView::PreCreateWindow(CREATESTRUCT& cs)
{
    if (!CWnd::PreCreateWindow(cs)) {
        return FALSE;
    }

    cs.style &= ~WS_BORDER;
    cs.lpszClass = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS,
                                       ::LoadCursor(nullptr, IDC_ARROW), HBRUSH(COLOR_WINDOW + 1), nullptr);

    return TRUE;
}

BOOL CChildView::PreTranslateMessage(MSG* pMsg)
{
#ifdef MPC_EXPERIMENTAL_NATIVE_SEEKBAR
#ifdef MPC_EXPERIMENTAL_NATIVE_DECORATION
    if (pMsg->message == WM_MOUSEMOVE || pMsg->message == WM_MOUSELEAVE)
        m_pMainFrame->PlaylistBar().UpdateNativeHover();
    if (m_pMainFrame->PlaylistBar().RouteNativePresentationInput(pMsg)) return TRUE;
#endif
    if (m_pMainFrame->ToolBar().RouteTransparentButtonInput(pMsg)) return TRUE;
    // Keyed toolbar pixels can route movement to the video beneath them.
    // Recognize the complete native mute-button rectangle, not just its ink.
    if (pMsg->message == WM_MOUSEMOVE) m_pMainFrame->ToolBar().UpdateVolumeFlyout(true);
#endif
#ifdef MPC_EXPERIMENTAL_ALPHA_OVERLAY
    UpdateFluentControls();
    if (pMsg->message == WM_MOUSEMOVE) {
        m_fluentProbe.Refresh(this, pMsg->hwnd);
    } else if (pMsg->message == WM_MOUSELEAVE) {
        m_fluentProbe.Refresh(this);
    }
#endif
    // filter interactive video controls mouse messages
    if (pMsg->hwnd != m_hWnd &&
            pMsg->message >= WM_MOUSEFIRST && pMsg->message <= WM_MOUSELAST &&
            m_pMainFrame->IsInteractiveVideo()) {
        switch (pMsg->message) {
            case WM_LBUTTONDOWN:
            case WM_LBUTTONUP:
                // let them through, interactive video controls will handle those
                break;
            case WM_MOUSEMOVE: {
                // duplicate those
                CPoint point(pMsg->lParam);
                ::MapWindowPoints(pMsg->hwnd, m_hWnd, &point, 1);
                VERIFY(PostMessage(pMsg->message, pMsg->wParam, MAKELPARAM(point.x, point.y)));
                break;
            }
            default: {
                // and handle others in this class
                CPoint point(pMsg->lParam);
                ::MapWindowPoints(pMsg->hwnd, m_hWnd, &point, 1);
                pMsg->lParam = MAKELPARAM(point.x, point.y);
                pMsg->hwnd = m_hWnd;
            }
        }
    }
    return CWnd::PreTranslateMessage(pMsg);
}

#ifdef MPC_EXPERIMENTAL_NATIVE_DECORATION
int CChildView::NativeHeaderBottom() const
{
    if (!m_topChromeHost.GetSafeHwnd()) return 0;
    CRect bounds; m_topChromeHost.GetWindowRect(bounds);
    ScreenToClient(bounds);
    return std::max(0L, bounds.bottom);
}

bool CChildView::EnsureNativeChromeHosts()
{
    if (m_chromeHosted) return true;
    if (!GetSafeHwnd() || !m_pMainFrame->SeekBar().GetSafeHwnd()
            || !m_pMainFrame->ToolBar().GetSafeHwnd()
            || m_pMainFrame->Controls().m_toolbars.size() != 5
            || m_pMainFrame->HasDedicatedFSVideoWindow()) return false;
    if (!m_topChromeHost.Ensure(this, m_pMainFrame, true)
            || !m_bottomChromeHost.Ensure(this, m_pMainFrame, false)) return false;
    for (const auto& entry : m_pMainFrame->Controls().m_toolbars) {
        const bool nativePaint = entry.first != CMainFrameControls::Toolbar::SEEKBAR
            && entry.first != CMainFrameControls::Toolbar::CONTROLS;
        if (!m_bottomChromeHost.Adopt(*entry.second, m_pMainFrame, nativePaint)) {
            m_bottomChromeHost.RestoreControls(); return false;
        }
    }
    // Layered artwork must not carry an already presented surface across
    // parents. Recreate only when adopting a previous fallback presentation.
    if (m_nativeHeader.GetSafeHwnd()) m_nativeHeader.DestroyWindow();
    if (m_nativeBackdrop.GetSafeHwnd()) m_nativeBackdrop.DestroyWindow();
    m_chromeHosted = true;
    return true;
}

void CChildView::UpdateProgrammeCaption()
{
    if (m_pMainFrame->PlaylistBar().UpdateProgrammeCaption()) UpdateNativeDecoration();
}

void CChildView::UpdateNativeDecoration()
{
    NativeResizeTiming::Scope timing(NativeResizeTiming::Decoration);
    if (m_refreshingNativeDecoration || !GetSafeHwnd() || !m_pMainFrame->CanHoverControls()) return;
    m_refreshingNativeDecoration = true;
    struct ResetFlag { bool& flag; ~ResetFlag() { flag = false; } } reset{m_refreshingNativeDecoration};
    if (m_pMainFrame->NativeChromeSizing()) {
        // Reuse normal host hide and playlist fade paths. Keep selection and
        // layout intact; defer expensive hidden artwork updates until exit.
        if (m_chromeHosted) {
            BOOL motion = TRUE; SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, &motion, 0);
            const bool animate = motion && AfxGetApp()->GetProfileInt(L"Settings", L"FluentChromeAnimation", 1) != 0;
            m_topChromeHost.Present(false, animate);
            m_bottomChromeHost.Present(false, animate);
        } else { m_nativeHeader.Hide(); m_nativeBackdrop.Hide(); }
        if (m_pMainFrame->PlaylistBar().UsesNativePopup())
            m_pMainFrame->PlaylistBar().RefreshNativePopup(CRect(0, 0, 0, 0), false, 96, false);
        return;
    }
    // Mount before the first artwork allocation, not after its first paint.
    // During frame construction native bars may not exist yet; wait for them.
    if (!m_chromeHosted && !m_pMainFrame->HasDedicatedFSVideoWindow()) {
        if (!m_pMainFrame->SeekBar().GetSafeHwnd()
                || !m_pMainFrame->ToolBar().GetSafeHwnd()) return;
        EnsureNativeChromeHosts();
    }
    CRect view; GetClientRect(view);
    timing.Bounds(view.Width(),view.Height());
    const unsigned height = m_pMainFrame->Controls().GetVisibleToolbarsHeight();
    const bool mediaLoaded = m_pMainFrame->GetLoadState() == MLS::LOADED;
    const bool videoLoaded = mediaLoaded && !m_pMainFrame->IsAudioOnly();
    const bool available = !m_bSwitchingFullscreen && IsWindowVisible()
        && !m_pMainFrame->IsIconic() && !m_pMainFrame->HasDedicatedFSVideoWindow();
    const bool nativeVisible = m_pMainFrame->Controls().ToolbarsCoverVideo() && height > 0;
    if (!available || view.IsRectEmpty()) {
        m_pMainFrame->PlaylistBar().PrepareNativePresentation(false);
        if (m_pMainFrame->PlaylistBar().UsesNativePopup())
            m_pMainFrame->PlaylistBar().RefreshNativePopup(CRect(0, 0, 0, 0), false, 96);
        if (m_chromeHosted) {
            m_topChromeHost.Present(false, false); m_bottomChromeHost.Present(false, false);
        }
        m_nativeHeader.Hide(); m_nativeBackdrop.Hide(); return;
    }
    CString title; m_pMainFrame->GetWindowText(title);
    CString captionTip;
    CPlaylistItem captionItem;
    CString displayTitle, displayTip;
    if (m_pMainFrame->PlaylistBar().GetCur(captionItem)
            && m_pMainFrame->PlaylistBar().GetDisplayCaption(captionItem, displayTitle, displayTip)) {
        if (!displayTitle.IsEmpty()) title = displayTitle;
        captionTip = displayTip;
    }
    const int dpi = m_pMainFrame->m_dpi.ScaleY(96);
    CRect bottom(view); bottom.top = std::max(view.top, view.bottom - int(height));
    const bool bottomVisible = nativeVisible && (videoLoaded || m_pMainFrame->IsStatusBarForcedForMessage());
    auto& playlist = m_pMainFrame->PlaylistBar();
    CRect playlistArea(0, 0, 0, 0);
    const bool playlistVisible = playlist.GetSafeHwnd() && playlist.IsWindowVisible() && !playlist.IsFloating();
    // The view owns the actual screen band, including native docking borders.
    // Reserve the selected footer height even while its controls are hidden.
    CRect playlistBand(view);
    playlistBand.top = std::min(view.bottom, LONG(view.top + m_pMainFrame->m_dpi.ScaleY(40)));
    const unsigned footerHeight = std::max(height, m_pMainFrame->Controls().GetToolbarsHeight());
    playlistBand.bottom = std::max(playlistBand.top, LONG(view.bottom - int(footerHeight)));
    ClientToScreen(playlistBand);
    const bool playlistTransparent = playlist.PrepareNativePresentation(!playlist.UsesNativePopup() && videoLoaded && AppIsThemeLoaded()
        && !playlist.IsFloating() && m_pMainFrame->Controls().ToolbarsCoverVideo(), playlistBand);
    if (playlistVisible) {
        if (playlistTransparent) playlistArea = playlist.GetNativePresentationRect();
        else playlist.GetParent()->GetWindowRect(playlistArea);
        ScreenToClient(playlistArea);
        playlistArea.IntersectRect(playlistArea, view);
    }
    CRect top(view);
    const int headerHeight = m_pMainFrame->m_dpi.ScaleY(40);
    if (!playlistArea.IsRectEmpty()) {
        // Window commands remain in the unobscured video area, like before.
        if (playlistArea.Width() >= view.Width()) {
            if (playlistArea.top <= view.top) top.top = playlistArea.bottom;
        } else if (playlistArea.top < view.top + headerHeight) {
            if (playlistArea.left <= view.left) top.left = playlistArea.right;
            else if (playlistArea.right >= view.right) top.right = playlistArea.left;
        }
    }
    top.bottom = std::min(bottomVisible ? bottom.top : view.bottom, top.top + headerHeight);
    const bool headerVisible = !mediaLoaded || nativeVisible;
    m_nativeHeader.titleTip = headerVisible ? captionTip : CString();
    if (m_chromeHosted) {
        BOOL systemMotion = TRUE; SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, &systemMotion, 0);
        const bool animate = mediaLoaded && systemMotion
            && AfxGetApp()->GetProfileInt(L"Settings", L"FluentChromeAnimation", 1) != 0;
        auto& controls = m_pMainFrame->Controls();
        std::vector<std::pair<CControlBar*, int>> rows;
        int totalHeight = 0;
        for (const auto& entry : controls.m_toolbars) {
            const bool text = entry.first != CMainFrameControls::Toolbar::SEEKBAR
                && entry.first != CMainFrameControls::Toolbar::CONTROLS;
            if (!controls.ControlChecked(entry.first) || (!mediaLoaded && !text)) continue;
            const int rowHeight = entry.second->CalcFixedLayout(TRUE, TRUE).cy;
            rows.push_back({entry.second, rowHeight}); totalHeight += rowHeight;
        }
        const unsigned visibleHosted = controls.GetVisibleHostedToolbarsHeight();
        CRect footer(view); footer.top = std::max(footer.top, footer.bottom-totalHeight);
        { NativeResizeTiming::Scope phase(NativeResizeTiming::Hosts);
        m_topChromeHost.Layout(top); m_bottomChromeHost.Layout(footer);
        }
        m_nativeBackdrop.separators.clear();
        int rowTop = 0;
        for (const auto& row : rows) {
            CRect rect(0, rowTop, footer.Width(), rowTop+row.second);
            CRect before; row.first->GetWindowRect(before); row.first->GetParent()->ScreenToClient(before);
            if (before != rect) row.first->SetWindowPos(nullptr, rect.left, rect.top, rect.Width(), rect.Height(),
                SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
            if (row.first != &m_pMainFrame->SeekBar() && row.first != &m_pMainFrame->ToolBar())
                m_nativeBackdrop.separators.push_back(rowTop);
            rowTop += row.second;
        }
        // Complete layout and update the toolbar's layered bitmap while the
        // viewport is still hidden/clipped. Showing it must not reuse an image
        // rendered at the previous fullscreen width.
        { NativeResizeTiming::Scope phase(NativeResizeTiming::Toolbar);
        m_pMainFrame->ToolBar().PrepareNativePresentation();
        }
        const CRect footerClient(0, 0, footer.Width(), footer.Height());
        m_nativeBackdrop.shadedAreas = {footerClient}; m_nativeBackdrop.headerExclusion.SetRectEmpty();
        if (!footerClient.IsRectEmpty()) {
            { NativeResizeTiming::Scope phase(NativeResizeTiming::Footer);
            m_nativeBackdrop.Refresh(m_bottomChromeHost.Content(), footerClient, false, CString(), dpi);
            }
            if (::GetWindow(m_nativeBackdrop.m_hWnd, GW_HWNDNEXT))
                m_nativeBackdrop.SetWindowPos(&wndBottom, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        { NativeResizeTiming::Scope phase(NativeResizeTiming::Header);
        m_nativeHeader.Refresh(m_topChromeHost.Content(), CRect(0, 0, top.Width(), top.Height()), true,
            mediaLoaded ? title : CString(), dpi, m_pMainFrame->IsFullScreenMode() || m_pMainFrame->IsZoomed());
        }
        m_topChromeHost.Present(headerVisible, animate);
        // The old video-only condition controlled decoration, not the real
        // toolbar. The hosted native controls must remain available for audio.
        m_bottomChromeHost.Present(nativeVisible && visibleHosted > 0, animate);
    } else {
        m_nativeBackdrop.shadedAreas.clear();
        if (bottomVisible) m_nativeBackdrop.shadedAreas.push_back(bottom);
        if (playlistTransparent && !playlistArea.IsRectEmpty()) m_nativeBackdrop.shadedAreas.push_back(playlistArea);
        m_nativeBackdrop.headerExclusion = headerVisible ? top : CRect(0, 0, 0, 0);
        if (!m_nativeBackdrop.shadedAreas.empty()) m_nativeBackdrop.Refresh(this, view, false, CString(), dpi);
        else m_nativeBackdrop.Hide();
        if (headerVisible) m_nativeHeader.Refresh(this, top, true,
            mediaLoaded ? title : CString(), dpi, m_pMainFrame->IsFullScreenMode() || m_pMainFrame->IsZoomed());
        else m_nativeHeader.Hide();
    }
    if (playlist.UsesNativePopup()) {
        // Fill the stable band between caption and full footer, even while
        // those controls are hidden. Position adds the same 12-DIP margins.
        CRect flyoutBand(playlistBand);
        playlist.nativePopupActivity = [this]() { m_pMainFrame->Controls().UpdateToolbarsVisibility(); };
        playlist.RefreshNativePopup(flyoutBand, mediaLoaded, dpi, nativeVisible);
    }
}
#endif

#ifdef MPC_EXPERIMENTAL_ALPHA_OVERLAY
void CChildView::UpdateFluentControls()
{
    if (m_updatingFluent || !GetSafeHwnd() || !m_pMainFrame->ToolBar().GetSafeHwnd()
            || !m_pMainFrame->SeekBar().GetSafeHwnd()) return;
    m_updatingFluent = true;
    struct ResetFlag { bool& flag; ~ResetFlag() { flag = false; } } reset{m_updatingFluent};
    if (!m_pMainFrame->m_OSD.overlayMessage) {
        m_pMainFrame->m_OSD.overlayMessage = [this](LPCWSTR message, int duration) {
            return m_fluentProbe.ShowFeedback(this, message, duration);
        };
    }
    auto& nativeToolbar = m_pMainFrame->ToolBar();
    auto& toolbar = nativeToolbar.GetToolBarCtrl();
    auto& seekbar = m_pMainFrame->SeekBar();
    // Keep hidden native input geometry usable without allowing it to cover video.
    CRect viewRect; GetClientRect(viewRect);
    for (CWnd* backend : {static_cast<CWnd*>(&nativeToolbar), static_cast<CWnd*>(&seekbar)}) {
        CRect rect; backend->GetClientRect(rect);
        if (rect.Width() != viewRect.Width() || rect.Height() < 24)
            backend->SetWindowPos(nullptr, 0, 0, viewRect.Width(), std::max(32, rect.Height()), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    nativeToolbar.UpdateOverlayCommandState();
    const bool toolbarSelected = m_pMainFrame->Controls().ControlChecked(CMainFrameControls::Toolbar::CONTROLS);
    const bool seekSelected = m_pMainFrame->Controls().ControlChecked(CMainFrameControls::Toolbar::SEEKBAR);
    std::vector<CFluentOverlayProbe::Button> buttons;
    if (toolbarSelected) {
        for (int i = 0; i < toolbar.GetButtonCount(); ++i) {
            TBBUTTON button = {};
            if (!toolbar.GetButton(i, &button) || (button.fsState & TBSTATE_HIDDEN) || (button.fsStyle & BTNS_SEP)) continue;
            if (button.idCommand == ID_VOLUME_MUTE) button.iBitmap = nativeToolbar.OverlayVolumeImage();
            const CString tip = nativeToolbar.OverlayButtonTip(button.idCommand);
            buttons.push_back({static_cast<UINT>(button.idCommand), button.iBitmap, button.fsState, tip});
        }
    }
    auto& volume = nativeToolbar.m_volctrl;
    int minimum = 0, maximum = 100; volume.GetRange(minimum, maximum);
    CImageList* images = toolbar.GetImageList();
    const bool volumeSelected = toolbarSelected && volume.GetSafeHwnd() && (volume.GetStyle() & WS_VISIBLE);
    m_fluentProbe.SetNativeLayout(std::move(buttons), images ? images->GetSafeHandle() : nullptr,
        toolbarSelected, seekSelected, volumeSelected, volume.GetPos() - minimum, maximum - minimum, AfxGetAppSettings().nToolbarAlignment);
    REFERENCE_TIME start, stop; seekbar.GetRange(start, stop);
    CString positionText, durationText;
    m_pMainFrame->m_wndStatusBar.GetOverlayTimeParts(positionText, durationText);
    m_fluentProbe.SetTimeParts(positionText, durationText, AfxGetAppSettings().fRemainingTime);
    const CString time = positionText + L" / " + durationText;
    m_fluentProbe.SetControlState(m_pMainFrame->IsFullScreenMode(), AfxGetAppSettings().fShowOSD, seekbar.CanOverlaySeek(), toolbarSelected || seekSelected,
        start, stop, seekbar.GetPos(), time);
    m_fluentProbe.Refresh(this);
}

bool CChildView::RouteFluentInput(const MSG& message)
{
    if (message.message == WM_MOUSELEAVE || message.message == WM_NCMOUSELEAVE
            || message.message == WM_NCMOUSEMOVE) {
        UpdateFluentControls();
        return false;
    }
    if (message.message == WM_KEYDOWN || message.message == WM_SYSKEYDOWN) {
        m_fluentProbe.Activity(message);
        UpdateFluentControls();
        return false;
    }
    if (message.message < WM_MOUSEFIRST || message.message > WM_MOUSELAST) return false;
    // Include movement over the original toolbar: leaving video is still a leave.
    UpdateFluentControls();
    const HWND seekbar = m_pMainFrame->SeekBar().GetSafeHwnd();
    const HWND volume = m_pMainFrame->ToolBar().m_volctrl.GetSafeHwnd();
    if (message.hwnd != m_hWnd && !::IsChild(m_hWnd, message.hwnd)
            && !(message.hwnd == seekbar && m_pMainFrame->SeekBar().DraggingThumb())
            && !(message.hwnd == volume && m_pMainFrame->ToolBar().m_volctrl.OverlayDragging())) return false;
    m_fluentProbe.Activity(message);
    UpdateFluentControls();
    return m_fluentProbe.RouteInput(message);
}

LRESULT CChildView::WindowProc(UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_CAPTURECHANGED) m_fluentProbe.CancelPress();
    if (message == WM_MOUSELEAVE) {
        m_fluentProbe.Refresh(this);
    } else if (message == WM_SIZE || message == WM_DESTROY || message == WM_SHOWWINDOW) {
        m_fluentProbe.Hide();
    }
    return __super::WindowProc(message, wParam, lParam);
}
#endif

IMPLEMENT_DYNAMIC(CChildView, CMouseWndWithArtView)

BEGIN_MESSAGE_MAP(CChildView, CMouseWndWithArtView)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_SIZE()
#ifdef MPC_EXPERIMENTAL_NATIVE_SEEKBAR
    ON_WM_WINDOWPOSCHANGING()
#endif
    ON_WM_NCHITTEST()
    ON_WM_NCLBUTTONDOWN()
END_MESSAGE_MAP()

void CChildView::OnPaint()
{
    CPaintDC dc(this);
#ifdef MPC_EXPERIMENTAL_NATIVE_DECORATION
    // The initial frame layout may run before the child is visible. Ensure
    // empty-window commands are present at its first real paint as well.
    if (m_pMainFrame->GetLoadState() != MLS::LOADED) UpdateNativeDecoration();
#endif
    m_pMainFrame->RepaintVideo();
}

#ifdef MPC_EXPERIMENTAL_NATIVE_SEEKBAR
void CChildView::OnWindowPosChanging(WINDOWPOS* position)
{
#ifdef MPC_EXPERIMENTAL_GEOMETRY_DIAGNOSTICS
    const RECT requested = {position->x, position->y,
        position->x + position->cx, position->y + position->cy};
#endif
    if (m_pMainFrame->NativeVideoLayout() && !(position->flags & SWP_NOSIZE)) {
        unsigned top = 0, left = 0, right = 0, bottom = 0;
        unsigned toolbarHeight = 0;
        unsigned hostedOverlap = 0;
        if (!m_pMainFrame->HasDedicatedFSVideoWindow()
                && m_pMainFrame->Controls().ToolbarsCoverVideo()) {
            toolbarHeight = m_pMainFrame->Controls().GetVisibleToolbarsHeight();
#ifdef MPC_EXPERIMENTAL_NATIVE_DECORATION
            // Hosted bars are no longer direct frame children and therefore
            // consume no native client layout space that the view must cover.
            if (m_chromeHosted) {
                hostedOverlap = std::min(toolbarHeight, m_pMainFrame->Controls().GetVisibleHostedToolbarsHeight());
                toolbarHeight -= hostedOverlap;
            }
#endif
            bottom = toolbarHeight;
            const auto& playlist = m_pMainFrame->PlaylistBar();
            const bool playlistVisible = playlist.GetSafeHwnd() && playlist.IsWindowVisible()
                && !playlist.IsFloating() && m_pMainFrame->GetLoadState() == MLS::LOADED;
            if (m_pMainFrame->Controls().PanelsCoverVideo() || playlistVisible) {
                m_pMainFrame->Controls().GetVisibleDockZones(top, left, right, bottom);
#ifdef MPC_EXPERIMENTAL_NATIVE_DECORATION
                if (m_chromeHosted) bottom -= std::min(bottom,
                    m_pMainFrame->Controls().GetVisibleHostedToolbarsHeight());
#endif
            }
        }
        // Extend the real video HWND across dock zones in this native layout
        // transaction, before WM_SIZE updates the renderer. No stale strip is
        // left beneath full-width controls when a side panel consumes width.
        position->x -= left; position->y -= top;
        position->cx += left + right; position->cy += top + bottom;
        // Both already-covered areas count for video/aspect calculations:
        // hosted controls are inside the view; other bars use the extension.
        m_pMainFrame->SetNativeVideoLayoutOverlap(toolbarHeight + hostedOverlap, CRect(left, top, right, bottom + hostedOverlap));
        if (left || top) position->flags &= ~SWP_NOMOVE;
        if (left || top || right || bottom) {
            position->hwndInsertAfter = HWND_BOTTOM;
            position->flags &= ~SWP_NOZORDER;
        }
    }
    // Keep the stock video view's valid-pixel policy. Discarding cached bits
    // is needed by our transparent chrome hosts, not by the real video HWND.
    // OnSize/OnPaint and the presenter still update the new video rectangle.
    __super::OnWindowPosChanging(position);
#ifdef MPC_EXPERIMENTAL_GEOMETRY_DIAGNOSTICS
    if (!(position->flags & SWP_NOSIZE)) {
        const RECT applied = {position->x, position->y,
            position->x + position->cx, position->y + position->cy};
        GeometryDiagnostics::Record(m_pMainFrame->NativeVideoLayout()
            ? "layout.pane" : "window.pane", m_hWnd, &requested, &applied);
    }
#endif
}
#endif

void CChildView::OnSize(UINT nType, int cx, int cy)
{
    __super::OnSize(nType, cx, cy);
    // Preserve the stock view-size notification path, including notifications
    // inside the frame's deferred child placement. The new client size is
    // already installed here; do not postpone its renderer update to the frame.
    if (!m_bSwitchingFullscreen) {
        m_pMainFrame->MoveVideoWindow();
    }
    // bitmap OSD draws into the renderer, so it never gets its own WM_SIZE
    if (m_pMainFrame->m_OSD.GetOSDType() == OSD_TYPE_BITMAP && m_pMainFrame->m_pVideoWnd == this) {
        m_pMainFrame->m_OSD.OnSize(nType, cx, cy);
    }
    m_pMainFrame->m_api.UpdateThumbnailClip();
#ifdef MPC_EXPERIMENTAL_NATIVE_DECORATION
    UpdateNativeDecoration();
#endif
#ifdef MPC_EXPERIMENTAL_GEOMETRY_DIAGNOSTICS
    TraceGeometry("ui.after-size");
#endif
}

LRESULT CChildView::OnNcHitTest(CPoint point)
{
    LRESULT ret = CWnd::OnNcHitTest(point);
    if (!m_pMainFrame->IsFullScreenMainFrame() && m_pMainFrame->IsFrameLessWindow()) {
        CRect rcFrame;
        GetWindowRect(&rcFrame);
        CRect rcClient(rcFrame);
        rcClient.InflateRect(-GetSystemMetrics(SM_CXSIZEFRAME), -GetSystemMetrics(SM_CYSIZEFRAME));

        if (rcFrame.PtInRect(point)) {
            if (point.x > rcClient.right) {
                if (point.y < rcClient.top) {
                    ret = HTTOPRIGHT;
                } else if (point.y > rcClient.bottom) {
                    ret = HTBOTTOMRIGHT;
                } else {
                    ret = HTRIGHT;
                }
            } else if (point.x < rcClient.left) {
                if (point.y < rcClient.top) {
                    ret = HTTOPLEFT;
                } else if (point.y > rcClient.bottom) {
                    ret = HTBOTTOMLEFT;
                } else {
                    ret = HTLEFT;
                }
            } else if (point.y < rcClient.top) {
                ret = HTTOP;
            } else if (point.y > rcClient.bottom) {
                ret = HTBOTTOM;
            }
        }
    }
    return ret;
}

void CChildView::OnNcLButtonDown(UINT nHitTest, CPoint point)
{
    BYTE flag = 0;
    switch (nHitTest) {
        case HTTOP:
            flag = WMSZ_TOP;
            break;
        case HTTOPLEFT:
            flag = WMSZ_TOPLEFT;
            break;
        case HTTOPRIGHT:
            flag = WMSZ_TOPRIGHT;
            break;
        case HTLEFT:
            flag = WMSZ_LEFT;
            break;
        case HTRIGHT:
            flag = WMSZ_RIGHT;
            break;
        case HTBOTTOM:
            flag = WMSZ_BOTTOM;
            break;
        case HTBOTTOMLEFT:
            flag = WMSZ_BOTTOMLEFT;
            break;
        case HTBOTTOMRIGHT:
            flag = WMSZ_BOTTOMRIGHT;
            break;
    }
    if (flag) {
#ifdef MPC_EXPERIMENTAL_NATIVE_DECORATION
        m_pMainFrame->BeginNativeChromeSizing();
#endif
        m_pMainFrame->SendMessage(WM_SYSCOMMAND, SC_SIZE | flag, MAKELPARAM(point.x, point.y));
    }
}

BOOL CChildView::OnEraseBkgnd(CDC* pDC) {
    return __super::OnEraseBkgnd(pDC);
}
