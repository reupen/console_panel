#include "pch.h"

#include "constants.h"
#include "text_host.h"

#include "main.h"

TextHost::TextHost(HWND wnd, IID iid_itexthost, std::optional<IID> iid_itexthost2)
    : m_wnd(wnd)
    , m_iid_itexthost(iid_itexthost)
    , m_iid_itexthost2(iid_itexthost2)
{
}

HRESULT STDMETHODCALLTYPE TextHost::QueryInterface(const IID& riid, void** ppvObject)
{
    if (riid == IID_IUnknown || riid == m_iid_itexthost || (m_iid_itexthost2 && riid == *m_iid_itexthost2)) {
        *ppvObject = this;
        AddRef();
        return S_OK;
    }

    *ppvObject = nullptr;
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE TextHost::AddRef()
{
    return ++m_ref_count;
}

ULONG STDMETHODCALLTYPE TextHost::Release()
{
    const auto count = --m_ref_count;

    if (count == 0)
        delete this;

    return count;
}

HDC TextHost::TxGetDC()
{
    return GetDC(m_wnd);
}

INT TextHost::TxReleaseDC(HDC hdc)
{
    return ReleaseDC(m_wnd, hdc);
}

BOOL TextHost::TxShowScrollBar(INT fnBar, BOOL fShow)
{
    ++m_show_scroll_bar_current_call_count;
    const auto result = ShowScrollBar(m_wnd, fnBar, fShow);
    --m_show_scroll_bar_current_call_count;

    if (result) {
        if (fnBar == SB_VERT || fnBar == SB_BOTH)
            scroll_bar_state(SB_VERT).is_shown = fShow;

        if (fnBar == SB_HORZ || fnBar == SB_BOTH)
            scroll_bar_state(SB_HORZ).is_shown = fShow;
    }

    sync_page_size(SB_VERT);
    sync_page_size(SB_HORZ);

    return result;
}

BOOL TextHost::TxEnableScrollBar(INT fuSBFlags, INT fuArrowflags)
{
    return EnableScrollBar(m_wnd, fuSBFlags, fuArrowflags);
}

BOOL TextHost::TxSetScrollRange(INT fnBar, LONG nMinPos, INT nMaxPos, BOOL fRedraw)
{
    auto& state = scroll_bar_state(fnBar);

    SCROLLINFO si{};
    si.cbSize = sizeof(SCROLLINFO);
    si.fMask = SIF_RANGE | SIF_PAGE;
    si.nPage = state.page_size;
    si.nMin = nMinPos;
    si.nMax = std::max(nMinPos, nMaxPos - 1l);
    SetScrollInfo(m_wnd, fnBar, &si, fRedraw);

    state.is_page_size_synced = true;

    return TRUE;
}

BOOL TextHost::TxSetScrollPos(INT fnBar, INT nPos, BOOL fRedraw)
{
    SCROLLINFO si{};
    si.cbSize = sizeof(SCROLLINFO);
    si.fMask = SIF_POS;
    si.nPos = nPos;
    const auto new_pos = SetScrollInfo(m_wnd, fnBar, &si, fRedraw);

    if (new_pos != si.nPos && !m_in_sync_scroll_pos) {
        m_in_sync_scroll_pos = true;
        SendMessage(m_wnd, MSG_SYNC_SCROLL_POS, fnBar, nPos);
        m_in_sync_scroll_pos = false;
    }

    return TRUE;
}

void TextHost::TxInvalidateRect(LPCRECT prc, BOOL fMode)
{
    InvalidateRect(m_wnd, prc, fMode);
}

void TextHost::TxViewChange(BOOL fUpdate)
{
    if (fUpdate) {
        UpdateWindow(m_wnd);
    }
}

BOOL TextHost::TxCreateCaret(HBITMAP hbmp, INT xWidth, INT yHeight)
{
    return CreateCaret(m_wnd, hbmp, xWidth, yHeight);
}

BOOL TextHost::TxShowCaret(BOOL fShow)
{
    return fShow ? ShowCaret(m_wnd) : HideCaret(m_wnd);
}

BOOL TextHost::TxSetCaretPos(INT x, INT y)
{
    return SetCaretPos(x, y);
}

BOOL TextHost::TxSetTimer(UINT idTimer, UINT uTimeout)
{
    return SetTimer(m_wnd, idTimer, uTimeout, nullptr) != 0;
}

void TextHost::TxKillTimer(UINT idTimer)
{
    KillTimer(m_wnd, idTimer);
}

void TextHost::TxScrollWindowEx(
    INT dx, INT dy, LPCRECT lprcScroll, LPCRECT lprcClip, HRGN hrgnUpdate, LPRECT lprcUpdate, UINT fuScroll)
{
    ScrollWindowEx(m_wnd, dx, dy, lprcScroll, lprcClip, hrgnUpdate, lprcUpdate, fuScroll);
}

void TextHost::TxSetCapture(BOOL fCapture)
{
    if (fCapture) {
        SetCapture(m_wnd);
    } else {
        ReleaseCapture();
    }
}

void TextHost::TxSetFocus()
{
    SetFocus(m_wnd);
}

void TextHost::TxSetCursor(HCURSOR hcur, BOOL fText)
{
    SetCursor(hcur);
}

BOOL TextHost::TxScreenToClient(LPPOINT lppt)
{
    return ScreenToClient(m_wnd, lppt);
}

BOOL TextHost::TxClientToScreen(LPPOINT lppt)
{
    return ClientToScreen(m_wnd, lppt);
}

HRESULT TextHost::TxActivate(LONG* plOldState)
{
    return S_OK;
}

HRESULT TextHost::TxDeactivate(LONG lNewState)
{
    return S_OK;
}

HRESULT TextHost::TxGetClientRect(LPRECT prc)
{
    GetClientRect(m_wnd, prc);
    return S_OK;
}

HRESULT TextHost::TxGetViewInset(LPRECT prc)
{
    // Note: HIMETRIC is used here (1px at 100% DPI = 2540 / 96)
    constexpr auto horizontal_padding = 80;
    SetRect(
        prc, horizontal_padding, 0, horizontal_padding, m_horizontal_scroll_bar_state.is_shown ? m_bottom_inset : 0);
    return S_OK;
}

HRESULT TextHost::TxGetCharFormat(const CHARFORMATW** ppCF)
{
    *ppCF = &m_char_format;
    return S_OK;
}

HRESULT TextHost::TxGetParaFormat(const PARAFORMAT** ppPF)
{
    *ppPF = &m_para_format;
    return S_OK;
}

COLORREF TextHost::TxGetSysColor(int nIndex)
{
    if (!m_colours)
        m_colours.emplace(console_colours_client_id);

    switch (nIndex) {
    case COLOR_WINDOW:
        return m_colours->get_colour(cui::colours::colour_background);
    case COLOR_WINDOWTEXT:
        return m_colours->get_colour(cui::colours::colour_text);
    case COLOR_HIGHLIGHT:
        return m_colours->get_colour(GetFocus() == m_wnd ? cui::colours::colour_selection_background
                                                         : cui::colours::colour_inactive_selection_background);
    case COLOR_HIGHLIGHTTEXT:
        return m_colours->get_colour(
            GetFocus() == m_wnd ? cui::colours::colour_selection_text : cui::colours::colour_inactive_selection_text);
    }

    return GetSysColor(nIndex);
}

HRESULT TextHost::TxGetBackStyle(TXTBACKSTYLE* pstyle)
{
    *pstyle = m_use_transparent_background ? TXTBACK_TRANSPARENT : TXTBACK_OPAQUE;
    return S_OK;
}

HRESULT TextHost::TxGetMaxLength(DWORD* plength)
{
    *plength = INFINITE;
    return S_OK;
}

HRESULT TextHost::TxGetScrollBars(DWORD* pdwScrollBar)
{
    *pdwScrollBar = WS_VSCROLL | ES_AUTOVSCROLL | WS_HSCROLL | (m_use_word_wrap ? 0 : ES_AUTOHSCROLL);
    return S_OK;
}

HRESULT TextHost::TxGetPasswordChar(TCHAR* pch)
{
    return S_FALSE;
}

HRESULT TextHost::TxGetAcceleratorPos(LONG* pcp)
{
    *pcp = -1;
    return S_OK;
}

HRESULT TextHost::TxGetExtent(LPSIZEL lpExtent)
{
    return E_NOTIMPL;
}

HRESULT TextHost::OnTxCharFormatChange(const CHARFORMATW* pcf)
{
    return S_OK;
}

HRESULT TextHost::OnTxParaFormatChange(const PARAFORMAT* ppf)
{
    return S_OK;
}

HRESULT TextHost::TxGetPropertyBits(DWORD dwMask, DWORD* pdwBits)
{
    const auto properties = TXTBIT_ALLOWBEEP | TXTBIT_MULTILINE | TXTBIT_READONLY
        | (m_use_word_wrap ? TXTBIT_WORDWRAP : 0) | TXTBIT_DISABLEDRAG;

    *pdwBits = properties & dwMask;
    return S_OK;
}

HRESULT TextHost::TxNotify(DWORD iNotify, void* pv)
{
    return S_OK;
}

HIMC TextHost::TxImmGetContext()
{
    return ImmGetContext(m_wnd);
}

void TextHost::TxImmReleaseContext(HIMC himc)
{
    ImmReleaseContext(m_wnd, himc);
}

HRESULT TextHost::TxGetSelectionBarWidth(LONG* lSelBarWidth)
{
    *lSelBarWidth = 0;
    return S_OK;
}

BOOL TextHost::TxIsDoubleClickPending()
{
    MSG msg{};
    if (PeekMessage(&msg, m_wnd, WM_LBUTTONDBLCLK, WM_LBUTTONDBLCLK, PM_NOREMOVE | PM_NOYIELD))
        return TRUE;

    return FALSE;
}

HRESULT TextHost::TxGetWindow(HWND* phwnd)
{
    *phwnd = m_wnd;
    return S_OK;
}

HRESULT TextHost::TxSetForegroundWindow()
{
    SetForegroundWindow(m_wnd);
    return S_OK;
}

HPALETTE TextHost::TxGetPalette()
{
    return nullptr;
}

HRESULT TextHost::TxGetEastAsianFlags(LONG* pFlags)
{
    *pFlags = ES_NOIME;
    return S_OK;
}

HCURSOR TextHost::TxSetCursor2(HCURSOR hcur, BOOL bText)
{
    return SetCursor(hcur);
}

void TextHost::TxFreeTextServicesNotification() {}

HRESULT TextHost::TxGetEditStyle(DWORD dwItem, DWORD* pdwData)
{
    *pdwData = 0;
    return S_OK;
}

HRESULT TextHost::TxGetWindowStyles(DWORD* pdwStyle, DWORD* pdwExStyle)
{
    *pdwStyle = static_cast<DWORD>(GetWindowLongPtr(m_wnd, GWL_STYLE));
    *pdwExStyle = static_cast<DWORD>(GetWindowLongPtr(m_wnd, GWL_EXSTYLE));
    return S_OK;
}

HRESULT TextHost::TxShowDropCaret(BOOL fShow, HDC hdc, LPCRECT prc)
{
    return E_NOTIMPL;
}

HRESULT TextHost::TxDestroyCaret()
{
    return E_NOTIMPL;
}

HRESULT TextHost::TxGetHorzExtent(LONG* plHorzExtent)
{
    *plHorzExtent = 0;
    return E_NOTIMPL;
}

bool TextHost::is_scroll_bar_shown(int bar) const
{
    const auto& state = scroll_bar_state(bar);
    return state.is_shown;
}

void TextHost::set_use_word_wrap(bool word_wrap)
{
    m_use_word_wrap = word_wrap;
}

void TextHost::set_use_transparent_background(bool transparent_background)
{
    m_use_transparent_background = transparent_background;
}

void TextHost::set_page_size(int bar, uint32_t page_size)
{
    auto& state = scroll_bar_state(bar);

    if (state.page_size == page_size)
        return;

    state.page_size = page_size;
    state.is_page_size_synced = false;

    sync_page_size(bar);
}

void TextHost::set_bottom_inset(int bottom_inset)
{
    m_bottom_inset = bottom_inset;
}

void TextHost::set_char_format(const CHARFORMAT2& char_format)
{
    m_char_format = char_format;
}

void TextHost::sync_page_size(int bar)
{
    auto& state = scroll_bar_state(bar);

    if (!state.is_shown || m_show_scroll_bar_current_call_count > 0 || state.is_page_size_synced)
        return;

    SCROLLINFO si{
        .cbSize = sizeof(si),
        .fMask = SIF_PAGE,
        .nPage = state.page_size,
    };
    SetScrollInfo(m_wnd, bar, &si, FALSE);

    state.is_page_size_synced = true;
}

wil::com_ptr<TextHost> create_text_host(HWND hwnd, IID iid_itexthost, std::optional<IID> iid_itexthost2)
{
    return new TextHost(hwnd, iid_itexthost, iid_itexthost2);
}
