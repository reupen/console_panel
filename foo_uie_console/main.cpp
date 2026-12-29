/**
 * \file main.cpp
 *
 * \brief Console panel component
 *
 * This component is an example of a multiple instance panel that takes
 * keyboard input
 *
 * It demonstrates the following relevant techniques:
 * - Using a windowless rich edit control
 * - Setting the font and colours of the control
 * - Keeping a list of active windows and updating them from a callback
 *   (in this case designed such that the callback may come from any thread)
 */

#include "pch.h"

#include "main.h"
#include "constants.h"

using namespace std::string_view_literals;
using namespace std::chrono_literals;

/** Declare some component information */
DECLARE_COMPONENT_VERSION("Console panel", console_panel::version,
    "compiled: " COMPILATION_DATE "\n"
    "with Panel API version: " UI_EXTENSION_VERSION

);

constexpr auto CP_UTF16 = 1200;
constexpr auto ID_TIMER = 667;

cfg_int cfg_last_edge_style(
    GUID{0x05550547, 0xbf98, 0x088c, {0xbe, 0x0e, 0x24, 0x95, 0xe4, 0x9b, 0x88, 0xc7}}, WI_EnumValue(EdgeStyle::None));

cfg_int cfg_last_timestamp_mode(GUID{0x83b57f5c, 0xa325, 0x49f5, {0x9f, 0x56, 0x0d, 0xab, 0xf0, 0xe8, 0x24, 0xa3}},
    WI_EnumValue(TimestampMode::Time));

cfg_bool cfg_last_hide_trailing_newline(
    {0x5db0b4d6, 0xf429, 0x4fc5, {0xb9, 0x1d, 0x29, 0x8e, 0xf3, 0x34, 0x75, 0x16}}, true);

cfg_bool cfg_last_use_word_wrap({0x57f51ff5, 0x1891, 0x4847, {0xb9, 0xa9, 0xaa, 0x80, 0x53, 0xa9, 0xf6, 0x4c}}, true);

cfg_bool cfg_last_use_transparent_background(
    {0xc433fd1c, 0x2b8d, 0x4db5, {0xab, 0x83, 0xb2, 0xe2, 0x72, 0x2e, 0xc7, 0x24}}, false);

constexpr auto major_config_version = 0;
constexpr auto minor_config_version = 0;

void ConsoleWindow::s_update_all_fonts()
{
    for (auto&& window : s_windows) {
        window->update_text_services_char_format();
    }
}

void ConsoleWindow::s_update_colours()
{
    for (auto&& window : s_windows) {
        if (window->get_wnd())
            RedrawWindow(window->get_wnd(), nullptr, nullptr, RDW_INVALIDATE);
    }
}

void ConsoleWindow::s_update_window_themes()
{
    for (auto&& window : s_windows) {
        window->set_window_theme();
    }
}

void ConsoleWindow::set_edge_style(EdgeStyle edge_style)
{
    m_edge_style = edge_style;
    cfg_last_edge_style = static_cast<int32_t>(edge_style);

    const auto flags = get_ex_styles();

    if (get_wnd()) {
        SetWindowLongPtr(get_wnd(), GWL_EXSTYLE, flags);
        SetWindowPos(get_wnd(), nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
}

void ConsoleWindow::set_timestamp_mode(TimestampMode mode)
{
    if (m_timestamp_mode == mode)
        return;

    m_last_processed_message_id.reset();
    cfg_last_timestamp_mode = WI_EnumValue(mode);
    m_timestamp_mode = mode;
    update_content_throttled();
}

void ConsoleWindow::set_use_word_wrap(bool new_value)
{
    if (m_use_word_wrap == new_value)
        return;

    m_use_word_wrap = new_value;
    cfg_last_use_word_wrap = new_value;
    update_text_services_word_wrap();
}

void ConsoleWindow::set_use_transparent_background(bool new_value)
{
    if (m_use_transparent_background == new_value)
        return;

    m_use_transparent_background = new_value;
    cfg_last_use_transparent_background = new_value;

    if (m_text_host)
        m_text_host->set_use_transparent_background(m_use_transparent_background);

    if (m_text_services)
        LOG_IF_FAILED(m_text_services->OnTxPropertyBitsChange(TXTBIT_BACKSTYLECHANGE, TXTBIT_BACKSTYLECHANGE));

    if (get_wnd())
        RedrawWindow(get_wnd(), nullptr, nullptr, RDW_INVALIDATE);
}

void ConsoleWindow::update_text_services_word_wrap()
{
    if (!m_text_services || !m_text_host)
        return;

    RedrawWindow(get_wnd(), nullptr, nullptr, RDW_INVALIDATE);

    m_text_host->set_use_word_wrap(m_use_word_wrap);

    const auto flags = TXTBIT_SCROLLBARCHANGE | TXTBIT_VIEWINSETCHANGE;
    LOG_IF_FAILED(m_text_services->OnTxPropertyBitsChange(
        flags | TXTBIT_WORDWRAP, flags | (m_use_word_wrap ? TXTBIT_WORDWRAP : 0)));

    set_page_size();
    sync_scroll_position();
}

void ConsoleWindow::s_on_message_received(std::string_view text)
{
    std::scoped_lock _(s_mutex);

    size_t offset{};
    std::string fixed_text;

    while (true) {
        const size_t index = text.find_first_of("\r\n"sv, offset);

        const auto fragment_length = index == std::string_view::npos ? std::string_view::npos : index - offset;
        const auto fragment = text.substr(offset, fragment_length);

        fixed_text.append(fragment);

        if (index == std::string_view::npos)
            break;

        offset = text.find_first_not_of('\r', index);

        if (offset == std::string_view::npos)
            break;

        if (text[offset] == '\n') {
            fixed_text.append("\r\n"sv);
            ++offset;
        }
    }

    const auto trim_pos = fixed_text.find_last_not_of("\r\n"sv);

    if (trim_pos == std::string::npos)
        return;

    fixed_text.resize(trim_pos + 1);

    s_messages.emplace_back(s_next_message_id++, mmh::to_utf16(fixed_text));

    /** Post a notification to all instances of the panel to update their display */
    for (auto&& wnd : s_notify_list) {
        PostMessage(wnd, MSG_UPDATE, 0, 0);
    }
}

void ConsoleWindow::copy() const
{
    if (!m_text_services)
        return;

    CHARRANGE selection{};
    LOG_IF_FAILED(m_text_services->TxSendMessage(EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&selection), nullptr));

    const auto has_selection = selection.cpMin != selection.cpMax;

    if (has_selection) {
        LOG_IF_FAILED(m_text_services->TxSendMessage(WM_COPY, 0, 0, nullptr));
        return;
    }

    GETTEXTLENGTHEX gtl{};
    gtl.flags = GTL_NUMCHARS | GTL_CLOSE | GTL_USECRLF;
    gtl.codepage = CP_UTF16;

    LRESULT text_length{};
    LOG_IF_FAILED(m_text_services->TxSendMessage(EM_GETTEXTLENGTHEX, reinterpret_cast<WPARAM>(&gtl), 0, &text_length));

    if (text_length <= 0)
        return;

    std::vector<wchar_t> buffer(text_length + 1);
    GETTEXTEX gt{};
    gt.cb = gsl::narrow<DWORD>(text_length * sizeof(wchar_t));
    gt.flags = GT_DEFAULT | GT_USECRLF;
    gt.codepage = CP_UTF16;

    if (FAILED(LOG_IF_FAILED(m_text_services->TxSendMessage(
            EM_GETTEXTEX, reinterpret_cast<WPARAM>(&gt), reinterpret_cast<LPARAM>(buffer.data()), nullptr))))
        return;

    uih::set_clipboard_data<const wchar_t>(CF_UNICODETEXT, {buffer.data(), buffer.size()}, get_wnd());
}

void ConsoleWindow::s_clear()
{
    {
        std::scoped_lock _(s_mutex);
        s_messages.clear();
    }

    for (auto&& window : s_windows)
        window->m_last_processed_message_id.reset();

    /** Post a notification to all instances of the panel to update their display */
    for (auto&& wnd : s_notify_list)
        PostMessage(wnd, MSG_UPDATE, 0, 0);
}

void ConsoleWindow::initialise_text_services()
{
    m_msftedit_module.reset(LoadLibraryEx(L"msftedit.dll", nullptr, LOAD_LIBRARY_SAFE_CURRENT_DIRS));

    if (!m_msftedit_module) {
        LOG_LAST_ERROR();
        return;
    }

    const auto create_text_services = GetProcAddressByFunctionDeclaration(m_msftedit_module.get(), CreateTextServices);
    m_shutdown_text_services = GetProcAddressByFunctionDeclaration(m_msftedit_module.get(), ShutdownTextServices);

    const auto iid_itexthost = reinterpret_cast<IID*>(GetProcAddress(m_msftedit_module.get(), "IID_ITextHost"));
    const auto iid_itexthost2 = reinterpret_cast<IID*>(GetProcAddress(m_msftedit_module.get(), "IID_ITextHost2"));

    if (!create_text_services || !m_shutdown_text_services || !iid_itexthost)
        return;

    m_text_host = create_text_host(
        get_wnd(), *iid_itexthost, iid_itexthost2 ? std::make_optional(*iid_itexthost2) : std::nullopt);
    m_text_host->set_use_word_wrap(m_use_word_wrap);
    m_text_host->set_use_transparent_background(m_use_transparent_background);

    wil::com_ptr<IUnknown> text_services;

    if (FAILED(LOG_IF_FAILED(create_text_services(nullptr, m_text_host.get(), &text_services))))
        return;

    const auto iid_itextservices = reinterpret_cast<IID*>(GetProcAddress(m_msftedit_module.get(), "IID_ITextServices"));

    if (!iid_itextservices)
        return;

    if (!text_services.try_query_to(*iid_itextservices, m_text_services.put_void()))
        return;

    LRESULT result{};
    LOG_IF_FAILED(m_text_services->TxSendMessage(EM_SETEDITSTYLE, SES_EXTENDBACKCOLOR, SES_EXTENDBACKCOLOR, &result));
    LOG_IF_FAILED(m_text_services->TxSendMessage(EM_SETEDITSTYLEEX, SES_EX_NOACETATESELECTION | SES_EX_USEMOUSEWPARAM,
        SES_EX_NOACETATESELECTION | SES_EX_USEMOUSEWPARAM, &result));

    update_text_services_char_format();

    LOG_IF_FAILED(m_text_services->OnTxInPlaceActivate(&m_client_rect));
}

void ConsoleWindow::update_text_services_char_format()
{
    if (!m_text_services || !m_text_host)
        return;

    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_FACE | CFM_SIZE | CFM_WEIGHT | CFM_ITALIC;

    const auto font = cui::fonts::get_font(console_font_id);
    const auto log_font = cui::fonts::get_log_font_with_fallback(console_font_id);

    wcscpy_s(cf.szFaceName, log_font.lfFaceName);
    cf.wWeight = static_cast<WORD>(font ? font->weight() : log_font.lfWeight);

    const auto is_italic_or_oblique = font
        ? (font->style() == DWRITE_FONT_STYLE_ITALIC || font->style() == DWRITE_FONT_STYLE_OBLIQUE)
        : log_font.lfItalic;

    cf.dwEffects = is_italic_or_oblique ? CFE_ITALIC : 0;
    cf.yHeight
        = font ? std::lround(font->size() * 15.0f) : MulDiv(-log_font.lfHeight, 1440, uih::get_system_dpi_cached().cy);

    m_text_host->set_char_format(cf);
    LOG_IF_FAILED(m_text_services->OnTxPropertyBitsChange(TXTBIT_CHARFORMATCHANGE, TXTBIT_CHARFORMATCHANGE));
}

void ConsoleWindow::append_text_services_text(wil::zwstring_view text)
{
    THROW_IF_FAILED(m_text_services->OnTxPropertyBitsChange(TXTBIT_READONLY, 0));

    const auto _ = wil::scope_exit(
        [&] { LOG_IF_FAILED(m_text_services->OnTxPropertyBitsChange(TXTBIT_READONLY, TXTBIT_READONLY)); });

    auto text_document_2 = m_text_services.query<ITextDocument2>();

    wil::com_ptr<ITextRange2> range;
    THROW_IF_FAILED(text_document_2->Range2(0, 0, &range));

    THROW_IF_FAILED(range->EndOf(tomStory, tomMove, nullptr));

    const auto bstr = wil::make_bstr(text.c_str());
    THROW_IF_FAILED(range->SetText(bstr.get()));
}

void ConsoleWindow::set_page_size()
{
    if (!m_text_services || !m_text_host)
        return;

    LONG page_size{};
    if (SUCCEEDED(LOG_IF_FAILED(m_text_services->TxGetVScroll(nullptr, nullptr, nullptr, &page_size, nullptr)))) {
        m_text_host->set_page_size(SB_VERT, page_size);
    }

    if (SUCCEEDED(LOG_IF_FAILED(m_text_services->TxGetHScroll(nullptr, nullptr, nullptr, &page_size, nullptr)))) {
        m_text_host->set_page_size(SB_HORZ, page_size);
    }
}

void ConsoleWindow::sync_scroll_position()
{
    if (!m_text_services || !m_text_host)
        return;

    const auto is_horizontal_shown = m_text_host->is_scroll_bar_shown(SB_HORZ);
    const auto is_vertical_shown = m_text_host->is_scroll_bar_shown(SB_VERT);

    if (!is_horizontal_shown && !is_vertical_shown)
        return;

    SCROLLINFO horz_si{sizeof(horz_si), SIF_POS};
    SCROLLINFO vert_si{sizeof(vert_si), SIF_POS};

    if (is_horizontal_shown)
        GetScrollInfo(get_wnd(), SB_HORZ, &horz_si);

    if (is_vertical_shown)
        GetScrollInfo(get_wnd(), SB_VERT, &vert_si);

    POINT pt{};
    LRESULT result{};
    LOG_IF_FAILED(m_text_services->TxSendMessage(EM_GETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&pt), &result));

    if (pt.x != horz_si.nPos || pt.y != vert_si.nPos) {
        pt.x = horz_si.nPos;
        pt.y = vert_si.nPos;
        LOG_IF_FAILED(m_text_services->TxSendMessage(EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&pt), &result));
    }
}

void ConsoleWindow::update_bottom_inset()
{
    if (!m_text_services || !m_text_host)
        return;

    try {
        const auto text_document = m_text_services.query<ITextDocument2>();

        wil::com_ptr<ITextRange2> range;
        THROW_IF_FAILED(text_document->Range2(0, 0, &range));

        constexpr long common_flags = tomStart | tomClientCoord | tomAllowOffClient | TA_LEFT;
        long x{};
        long top{};
        long bottom{};

        THROW_IF_FAILED(range->GetPoint(common_flags | TA_TOP, &x, &top));
        THROW_IF_FAILED(range->GetPoint(common_flags | TA_BOTTOM, &x, &bottom));
        const auto line_height = bottom - top;

        const auto bottom_inset = line_height > 0
            ? MulDiv(wil::rect_height(m_client_rect) % line_height, 2540, uih::get_system_dpi_cached().cy)
            : 0;

        m_text_host->set_bottom_inset(bottom_inset);
    }
    CATCH_LOG();
}

void ConsoleWindow::get_config(stream_writer* writer, abort_callback& abort) const
{
    writer->write_lendian_t(major_config_version, abort);
    writer->write_lendian_t(static_cast<int32_t>(m_edge_style), abort);
    writer->write_object_t(m_hide_trailing_newline, abort);
    writer->write_lendian_t(static_cast<int32_t>(m_timestamp_mode), abort);
    writer->write_object_t(minor_config_version, abort);
    writer->write_object_t(m_use_word_wrap, abort);
    writer->write_object_t(m_use_transparent_background, abort);
}

void ConsoleWindow::set_config(stream_reader* reader, t_size p_size, abort_callback& abort)
{
    int32_t version{};
    try {
        reader->read_lendian_t(version, abort);
    } catch (const exception_io_data_truncation&) {
        return;
    }

    if (version > major_config_version)
        return;

    std::optional<int32_t> minor_config_version{};

    m_edge_style = static_cast<EdgeStyle>(reader->read_lendian_t<int32_t>(abort));

    // Gracefully handle newer fields that won't have been written by old versions of the panel
    try {
        m_hide_trailing_newline = reader->read_object_t<bool>(abort);
        m_timestamp_mode = static_cast<TimestampMode>(reader->read_lendian_t<int32_t>(abort));
        minor_config_version = reader->read_object_t<int32_t>(abort);
    } catch (const exception_io_data_truncation&) {
    }

    if (!minor_config_version || *minor_config_version < 0)
        return;

    m_use_word_wrap = reader->read_object_t<bool>(abort);
    m_use_transparent_background = reader->read_object_t<bool>(abort);
}

class TimestampModeMenuNode : public uie::menu_node_popup_t {
public:
    TimestampModeMenuNode(service_ptr_t<ConsoleWindow> window)
    {
        const auto current_timestamp_mode = window->get_timestamp_mode();

        m_nodes.emplace_back("None", "Do not show timestamps for each message",
            current_timestamp_mode == TimestampMode::None ? state_radiochecked : 0,
            [window] { window->set_timestamp_mode(TimestampMode::None); });

        m_nodes.emplace_back("Time", "Show times for each message",
            current_timestamp_mode == TimestampMode::Time ? state_radiochecked : 0,
            [window] { window->set_timestamp_mode(TimestampMode::Time); });

        m_nodes.emplace_back("Date and time", "Show dates and times for each message",
            current_timestamp_mode == TimestampMode::DateAndTime ? state_radiochecked : 0,
            [window] { window->set_timestamp_mode(TimestampMode::DateAndTime); });
    }

    t_size get_children_count() const override { return m_nodes.size(); }
    void get_child(t_size index, uie::menu_node_ptr& p_out) const override
    {
        if (index < m_nodes.size())
            p_out = new uie::simple_command_menu_node(m_nodes[index]);
    }
    bool get_display_data(pfc::string_base& p_out, unsigned& p_state) const override
    {
        p_out = "Timestamps";
        return true;
    }

private:
    std::vector<uie::simple_command_menu_node> m_nodes;
};

class EdgeStyleMenuNode : public uie::menu_node_popup_t {
public:
    EdgeStyleMenuNode(service_ptr_t<ConsoleWindow> window)
    {
        const auto current_edge_style = window->get_edge_style();

        m_nodes.emplace_back("None", "Set the edge style to 'None'",
            current_edge_style == EdgeStyle::None ? state_radiochecked : 0,
            [window] { window->set_edge_style(EdgeStyle::None); });

        m_nodes.emplace_back("Sunken", "Set the edge style to 'Sunken'",
            current_edge_style == EdgeStyle::Sunken ? state_radiochecked : 0,
            [window] { window->set_edge_style(EdgeStyle::Sunken); });

        m_nodes.emplace_back("Grey", "Set the edge style to 'Grey'",
            current_edge_style == EdgeStyle::Grey ? state_radiochecked : 0,
            [window] { window->set_edge_style(EdgeStyle::Grey); });
    }

    t_size get_children_count() const override { return m_nodes.size(); }
    void get_child(t_size index, uie::menu_node_ptr& p_out) const override
    {
        if (index < m_nodes.size())
            p_out = new uie::simple_command_menu_node(m_nodes[index]);
    }
    bool get_display_data(pfc::string_base& p_out, unsigned& p_state) const override
    {
        p_out = "Edge style";
        return true;
    }

private:
    std::vector<uie::simple_command_menu_node> m_nodes;
};

void ConsoleWindow::get_menu_items(uie::menu_hook_t& p_hook)
{
    p_hook.add_node(new TimestampModeMenuNode(this));
    p_hook.add_node(new EdgeStyleMenuNode(this));
}

long ConsoleWindow::get_ex_styles() const
{
    if (m_edge_style == EdgeStyle::Sunken)
        return WS_EX_CLIENTEDGE;

    if (m_edge_style == EdgeStyle::Grey)
        return WS_EX_STATICEDGE;

    return 0;
}

void ConsoleWindow::update_content()
{
    if (!m_text_services)
        return;

    const auto _scope_exit = wil::scope_exit([this] { m_last_update_time_point = std::chrono::steady_clock::now(); });

    const std::locale locale("");

    std::scoped_lock _(s_mutex);
    std::wstring buffer;
    buffer.reserve(1024);

    tm local_time{};

    if (m_timestamp_mode != TimestampMode::None)
        _tzset();

    auto should_append_newline = m_last_processed_message_id.has_value();

    for (auto iter = s_messages.begin(); iter != s_messages.end(); ++iter) {
        if (m_last_processed_message_id && iter->m_id <= *m_last_processed_message_id)
            continue;

        if (should_append_newline)
            buffer.append(L"\r\n"sv);

        const auto timestamp_time_t = std::chrono::system_clock::to_time_t(iter->m_timestamp);
        const auto localtime_result = localtime_s(&local_time, &timestamp_time_t);

        if (localtime_result != 0 || m_timestamp_mode == TimestampMode::None)
            buffer.append(iter->m_message);
        else if (m_timestamp_mode == TimestampMode::DateAndTime)
            fmt::format_to(std::back_inserter(buffer), locale, L"[{:L%c}] {}", local_time, iter->m_message);
        else
            fmt::format_to(std::back_inserter(buffer), locale, L"[{:L%X}] {}", local_time, iter->m_message);

        should_append_newline = true;
    }

    if (m_last_processed_message_id && buffer.empty())
        return;

    if (m_last_processed_message_id) {
        try {
            append_text_services_text(buffer);
        } catch (...) {
            LOG_CAUGHT_EXCEPTION();
            m_last_processed_message_id.reset();
            return;
        }
    } else {
        if (FAILED(LOG_IF_FAILED(m_text_services->TxSetText(buffer.c_str()))))
            return;
    }

    if (!s_messages.empty())
        m_last_processed_message_id = s_messages.back().m_id;

    PostMessage(get_wnd(), MSG_SCROLL_TO_END, 0, 0);
}

void ConsoleWindow::update_content_throttled() noexcept
{
    if (m_timer_active)
        return;

    const auto now = std::chrono::steady_clock::now();
    const auto time_since_last_update = now - m_last_update_time_point;

    if (time_since_last_update < 250ms) {
        const auto ms_since_last_update
            = std::chrono::duration_cast<std::chrono::milliseconds>((now - m_last_update_time_point)).count();

        if (SetTimer(get_wnd(), ID_TIMER, 250 - gsl::narrow<uint32_t>(ms_since_last_update), nullptr) != 0)
            m_timer_active = true;
    }

    if (!m_timer_active)
        update_content();
}

LRESULT ConsoleWindow::on_message(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        /**
         * Store a pointer to ourselves in this list, used for global notifications (in the main thread)
         * which updates instances of our panel.
         */
        s_windows.emplace_back(this);
        {
            std::scoped_lock _(s_mutex);
            /** Store a window handle in this list, used in global notifications (in any thread) which
             * updates the panels */
            s_notify_list.emplace_back(wnd);
        }

        const auto ex_styles = get_ex_styles();
        SetWindowLongPtr(wnd, GWL_EXSTYLE, ex_styles);

        GetClientRect(wnd, &m_client_rect);

        initialise_text_services();
        update_bottom_inset();

        if (m_text_services) {
            LOG_IF_FAILED(m_text_services->OnTxPropertyBitsChange(
                TXTBIT_CLIENTRECTCHANGE | TXTBIT_EXTENTCHANGE, TXTBIT_CLIENTRECTCHANGE | TXTBIT_EXTENTCHANGE));
        }

        set_window_theme();
        set_page_size();

        SendMessage(wnd, MSG_UPDATE, 0, 0);
        return 0;
    }
    case WM_TIMER:
        if (wp == ID_TIMER) {
            KillTimer(wnd, ID_TIMER);
            m_timer_active = false;
            update_content();
            return 0;
        }
        break;
    case MSG_UPDATE:
        update_content_throttled();
        return 0;
    case MSG_SYNC_SCROLL_POS:
        sync_scroll_position();
        return 0;
    case MSG_SCROLL_TO_END:
        if (m_text_services)
            LOG_IF_FAILED(m_text_services->TxSendMessage(WM_VSCROLL, SB_BOTTOM, 0, nullptr));
        return 0;
    case WM_SIZE: {
        GetClientRect(wnd, &m_client_rect);
        update_bottom_inset();

        RedrawWindow(wnd, nullptr, nullptr, RDW_INVALIDATE);

        if (!m_text_services)
            return 0;

        const auto flags = TXTBIT_CLIENTRECTCHANGE | TXTBIT_EXTENTCHANGE;
        LOG_IF_FAILED(m_text_services->OnTxPropertyBitsChange(flags, flags));

        set_page_size();
        sync_scroll_position();

        return 0;
    }
    case WM_MOUSEACTIVATE:
        return MA_ACTIVATE;
    case WM_SETFOCUS:
        RedrawWindow(wnd, nullptr, nullptr, RDW_INVALIDATE);
        break;
    case WM_KILLFOCUS:
        RedrawWindow(wnd, nullptr, nullptr, RDW_INVALIDATE);
        break;
    case WM_ERASEBKGND:
        return FALSE;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        auto dc = wil::BeginPaint(wnd, &ps);
        uih::BufferedDC buffered_dc(dc.get(), ps.rcPaint);

        if (m_use_transparent_background) {
            uie::win32::paint_background_using_parent(wnd, buffered_dc.get(), false);
        } else {
            if (!m_colours)
                m_colours.emplace(console_colours_client_id);

            const auto _ = wil::SelectObject(buffered_dc.get(), GetStockObject(DC_BRUSH));
            SetDCBrushColor(buffered_dc.get(), m_colours->get_colour(cui::colours::colour_background));
            PatBlt(buffered_dc.get(), ps.rcPaint.left, ps.rcPaint.top, wil::rect_width(ps.rcPaint),
                wil::rect_height(ps.rcPaint), PATCOPY);
        }

        if (m_text_services) {
            RECTL rc_draw{m_client_rect.left, m_client_rect.top, m_client_rect.right, m_client_rect.bottom};
            LOG_IF_FAILED(m_text_services->TxDraw(DVASPECT_CONTENT, 0, nullptr, nullptr, buffered_dc.get(), nullptr,
                &rc_draw, nullptr, &ps.rcPaint, nullptr, 0, TXTVIEW_ACTIVE));
        }

        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) != HTCLIENT)
            break;

        if (m_text_services) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(wnd, &pt);
            LOG_IF_FAILED(m_text_services->OnTxSetCursor(
                DVASPECT_CONTENT, -1, nullptr, nullptr, nullptr, nullptr, nullptr, pt.x, pt.y));
            return 0;
        }

        SetCursor(LoadCursor(nullptr, IDC_ARROW));
        return 0;
    case WM_MOUSEWHEEL:
        if (wp & MK_CONTROL)
            return 0;
        break;
    case WM_KEYDOWN:
        if (get_host()->get_keyboard_shortcuts_enabled() && wp != VK_LEFT && wp != VK_RIGHT && wp != VK_UP
            && wp != VK_DOWN && g_process_keydown_keyboard_shortcuts(wp)) {
            return 0;
        }

        if (wp == VK_TAB) {
            g_on_tab(wnd);
            return 0;
        }
        break;
    case WM_SYSKEYDOWN:
        if (get_host()->get_keyboard_shortcuts_enabled() && g_process_keydown_keyboard_shortcuts(wp))
            return 0;
        break;
    case WM_CONTEXTMENU: {
        POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        const auto from_keyboard = pt.x == -1 && pt.y == -1;

        if (!from_keyboard && DefWindowProc(wnd, WM_NCHITTEST, 0, lp) != HTCLIENT)
            break;

        if (from_keyboard) {
            pt.x = m_client_rect.left + (m_client_rect.right - m_client_rect.left) / 2;
            pt.y = m_client_rect.top + (m_client_rect.bottom - m_client_rect.top) / 2;
            ClientToScreen(wnd, &pt);
        }

        uih::Menu menu;
        uih::MenuCommandCollector command_collector;

        menu.append_command(command_collector.add([this] { copy(); }), L"Copy");
        menu.append_separator();
        menu.append_command(command_collector.add([] { s_clear(); }), L"Clear");
        menu.append_separator();

        uih::Menu timestamp_mode_submenu;
        timestamp_mode_submenu.append_command(
            command_collector.add([this] { set_timestamp_mode(TimestampMode::None); }), L"None",
            {.is_radio_checked = m_timestamp_mode == TimestampMode::None});
        timestamp_mode_submenu.append_command(
            command_collector.add([this] { set_timestamp_mode(TimestampMode::Time); }), L"Time",
            {.is_radio_checked = m_timestamp_mode == TimestampMode::Time});
        timestamp_mode_submenu.append_command(
            command_collector.add([this] { set_timestamp_mode(TimestampMode::DateAndTime); }), L"Date and time",
            {.is_radio_checked = m_timestamp_mode == TimestampMode::DateAndTime});
        menu.append_submenu(std::move(timestamp_mode_submenu), L"Timestamps");

        uih::Menu edge_style_submenu;
        edge_style_submenu.append_command(command_collector.add([this] { set_edge_style(EdgeStyle::None); }), L"None",
            {.is_radio_checked = m_edge_style == EdgeStyle::None});
        edge_style_submenu.append_command(command_collector.add([this] { set_edge_style(EdgeStyle::Sunken); }),
            L"Sunken", {.is_radio_checked = m_edge_style == EdgeStyle::Sunken});
        edge_style_submenu.append_command(command_collector.add([this] { set_edge_style(EdgeStyle::Grey); }), L"Grey",
            {.is_radio_checked = m_edge_style == EdgeStyle::Grey});

        menu.append_submenu(std::move(edge_style_submenu), L"Edge style");

        menu.append_command(command_collector.add([this] { set_use_word_wrap(!m_use_word_wrap); }), L"Word wrap",
            {.is_checked = m_use_word_wrap});

        menu.append_command(
            command_collector.add([this] { set_use_transparent_background(!m_use_transparent_background); }),
            L"Transparent background", {.is_checked = m_use_transparent_background});

        menu_helpers::win32_auto_mnemonics(menu.get());

        const auto cmd = menu.run(wnd, pt);

        command_collector.execute(cmd);

        return 0;
    }
    case WM_CLOSE:
        return 0;
    case WM_DESTROY:
        std::erase(s_windows, this);

        {
            std::scoped_lock _(s_mutex);
            std::erase(s_notify_list, wnd);
        }
        return 0;
    case WM_NCDESTROY:
        if (m_text_services)
            LOG_IF_FAILED(m_shutdown_text_services(m_text_services.detach()));

        m_text_host.reset();
        m_colours.reset();
        return 0;
    }

    if (m_text_services) {
        HRESULT hr{};
        if (LRESULT result{}; SUCCEEDED(hr = m_text_services->TxSendMessage(msg, wp, lp, &result)) && hr != S_FALSE)
            return result;
    }

    return DefWindowProc(wnd, msg, wp, lp);
}

void ConsoleWindow::set_window_theme() const
{
    if (get_wnd())
        SetWindowTheme(get_wnd(), cui::colours::is_dark_mode_active() ? L"DarkMode_Explorer" : nullptr, nullptr);
}

static uie::window_factory<ConsoleWindow> console_window_factory;

class ConsoleReceiver : public console_receiver {
    /**
     * We assume that this function may be called from any thread.
     *
     * However, in most callbacks you would want to use, you can assume calls
     * come from the main thread.
     *
     * Check the documentation of the callback to find out if this is true for
     * the callback you wish to use.
     */
    void print(const char* p_message, size_t p_message_length) override
    {
        ConsoleWindow::s_on_message_received({p_message, strnlen_s(p_message, p_message_length)});
    }
};

static service_factory_single_t<ConsoleReceiver> console_console_receiver;

class ConsoleFontClient : public cui::fonts::client {
public:
    const GUID& get_client_guid() const override { return console_font_id; }

    void get_name(pfc::string_base& p_out) const override { p_out = "Console"; }

    cui::fonts::font_type_t get_default_font_type() const override { return cui::fonts::font_type_labels; }

    void on_font_changed() const override { ConsoleWindow::s_update_all_fonts(); }
};

class ConsoleColourClient : public cui::colours::client {
public:
    const GUID& get_client_guid() const override { return console_colours_client_id; }
    void get_name(pfc::string_base& p_out) const override { p_out = "Console"; }

    uint32_t get_supported_colours() const override
    {
        return cui::colours::colour_flag_background | cui::colours::colour_flag_text
            | cui::colours::colour_flag_selection_background | cui::colours::colour_flag_selection_text
            | cui::colours::colour_flag_inactive_selection_background
            | cui::colours::colour_flag_inactive_selection_text;
    }

    uint32_t get_supported_bools() const override { return cui::colours::bool_flag_dark_mode_enabled; }

    bool get_themes_supported() const override { return false; }

    void on_bool_changed(uint32_t mask) const override
    {
        if (mask & cui::colours::bool_flag_dark_mode_enabled) {
            ConsoleWindow::s_update_window_themes();
        }
    }
    void on_colour_changed(uint32_t mask) const override { ConsoleWindow::s_update_colours(); }
};

static ConsoleFontClient::factory<ConsoleFontClient> console_font_client;
static ConsoleColourClient::factory<ConsoleColourClient> console_colour_client;
