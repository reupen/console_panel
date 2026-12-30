#pragma once

class TextHost : public ITextHost2 {
public:
    TextHost(HWND wnd, IID iid_itexthost, std::optional<IID> iid_itexthost2);
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    HDC TxGetDC() override;
    INT TxReleaseDC(HDC hdc) override;
    BOOL TxShowScrollBar(INT fnBar, BOOL fShow) override;
    BOOL TxEnableScrollBar(INT fuSBFlags, INT fuArrowflags) override;
    BOOL TxSetScrollRange(INT fnBar, LONG nMinPos, INT nMaxPos, BOOL fRedraw) override;
    BOOL TxSetScrollPos(INT fnBar, INT nPos, BOOL fRedraw) override;
    void TxInvalidateRect(LPCRECT prc, BOOL fMode) override;
    void TxViewChange(BOOL fUpdate) override;
    BOOL TxCreateCaret(HBITMAP hbmp, INT xWidth, INT yHeight) override;
    BOOL TxShowCaret(BOOL fShow) override;
    BOOL TxSetCaretPos(INT x, INT y) override;
    BOOL TxSetTimer(UINT idTimer, UINT uTimeout) override;
    void TxKillTimer(UINT idTimer) override;
    void TxScrollWindowEx(INT dx, INT dy, LPCRECT lprcScroll, LPCRECT lprcClip, HRGN hrgnUpdate, LPRECT lprcUpdate,
        UINT fuScroll) override;
    void TxSetCapture(BOOL fCapture) override;
    void TxSetFocus() override;
    void TxSetCursor(HCURSOR hcur, BOOL fText) override;
    BOOL TxScreenToClient(LPPOINT lppt) override;
    BOOL TxClientToScreen(LPPOINT lppt) override;
    HRESULT TxActivate(LONG* plOldState) override;
    HRESULT TxDeactivate(LONG lNewState) override;
    HRESULT TxGetClientRect(LPRECT prc) override;
    HRESULT TxGetViewInset(LPRECT prc) override;
    HRESULT TxGetCharFormat(const CHARFORMATW** ppCF) override;
    HRESULT TxGetParaFormat(const PARAFORMAT** ppPF) override;
    COLORREF TxGetSysColor(int nIndex) override;
    HRESULT TxGetBackStyle(TXTBACKSTYLE* pstyle) override;
    HRESULT TxGetMaxLength(DWORD* plength) override;
    HRESULT TxGetScrollBars(DWORD* pdwScrollBar) override;
    HRESULT TxGetPasswordChar(TCHAR* pch) override;
    HRESULT TxGetAcceleratorPos(LONG* pcp) override;
    HRESULT TxGetExtent(LPSIZEL lpExtent) override;
    HRESULT OnTxCharFormatChange(const CHARFORMATW* pcf) override;
    HRESULT OnTxParaFormatChange(const PARAFORMAT* ppf) override;
    HRESULT TxGetPropertyBits(DWORD dwMask, DWORD* pdwBits) override;
    HRESULT TxNotify(DWORD iNotify, void* pv) override;
    HIMC TxImmGetContext() override;
    void TxImmReleaseContext(HIMC himc) override;
    HRESULT TxGetSelectionBarWidth(LONG* lSelBarWidth) override;
    BOOL TxIsDoubleClickPending() override;
    HRESULT TxGetWindow(HWND* phwnd) override;
    HRESULT TxSetForegroundWindow() override;
    HPALETTE TxGetPalette() override;
    HRESULT TxGetEastAsianFlags(LONG* pFlags) override;
    HCURSOR TxSetCursor2(HCURSOR hcur, BOOL bText) override;
    void TxFreeTextServicesNotification() override;
    HRESULT TxGetEditStyle(DWORD dwItem, DWORD* pdwData) override;
    HRESULT TxGetWindowStyles(DWORD* pdwStyle, DWORD* pdwExStyle) override;
    HRESULT TxShowDropCaret(BOOL fShow, HDC hdc, LPCRECT prc) override;
    HRESULT TxDestroyCaret() override;
    HRESULT TxGetHorzExtent(LONG* plHorzExtent) override;

    bool is_scroll_bar_shown(int bar) const;
    void set_use_word_wrap(bool word_wrap);
    void set_use_transparent_background(bool transparent_background);
    void set_page_size(int bar, uint32_t page_size);
    void set_bottom_inset(int bottom_inset);
    void set_char_format(const CHARFORMAT2& char_format);

private:
    struct ScrollBarState {
        bool is_shown{};
        uint32_t page_size{};
        bool is_page_size_synced{true};
    };

    auto& scroll_bar_state(this auto& self, int bar) noexcept
    {
        return bar == SB_HORZ ? self.m_horizontal_scroll_bar_state : self.m_vertical_scroll_bar_state;
    }

    void sync_page_size(int bar);

    HWND m_wnd{};
    std::atomic<uint32_t> m_ref_count{};
    IID m_iid_itexthost{};
    std::optional<IID> m_iid_itexthost2{};
    bool m_in_sync_scroll_pos{};
    int m_show_scroll_bar_current_call_count{};
    bool m_use_word_wrap{true};
    int m_bottom_inset{};
    bool m_use_transparent_background{};
    CHARFORMAT2 m_char_format{sizeof(CHARFORMAT2)};
    PARAFORMAT2 m_para_format{sizeof(PARAFORMAT2)};
    ScrollBarState m_horizontal_scroll_bar_state{};
    ScrollBarState m_vertical_scroll_bar_state{};
    std::optional<cui::colours::helper> m_colours;
};

wil::com_ptr<TextHost> create_text_host(HWND hwnd, IID iid_itexthost, std::optional<IID> iid_itexthost2);
