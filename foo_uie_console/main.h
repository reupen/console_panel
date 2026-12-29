#pragma once

#define NOMINMAX

#include "text_host.h"
#include "version.h"

/**
 * This is the unique GUID identifying our panel. You should not re-use this one
 * and generate your own using GUIDGEN.
 */
constexpr GUID window_id{0x3c85d0a9, 0x19d5, 0x4144, {0xbc, 0xc2, 0x94, 0x9a, 0xb7, 0x64, 0x23, 0x3a}};

extern cfg_int cfg_last_edge_style;
extern cfg_int cfg_last_timestamp_mode;
extern cfg_bool cfg_last_hide_trailing_newline;
extern cfg_bool cfg_last_use_word_wrap;
extern cfg_bool cfg_last_use_transparent_background;

enum class EdgeStyle : int32_t {
    None = 0,
    Sunken = 1,
    Grey = 2,
};

enum class TimestampMode : int32_t {
    None = 0,
    Time = 1,
    DateAndTime = 2,
};

constexpr auto MSG_UPDATE = WM_USER + 3;
constexpr auto MSG_SYNC_SCROLL_POS = WM_USER + 4;
constexpr auto MSG_SCROLL_TO_END = WM_USER + 5;

class Message {
public:
    uint64_t m_id{};
    std::chrono::system_clock::time_point m_timestamp;
    std::wstring m_message;

    Message(uint64_t id, std::wstring message)
        : m_id(id)
        , m_timestamp(std::chrono::system_clock::now())
        , m_message(std::move(message))
    {
    }
};

class ConsoleWindow : public uie::container_uie_window_v3 {
public:
    static void s_update_all_fonts();
    static void s_update_colours();
    static void s_update_window_themes();
    static void s_on_message_received(std::string_view text); // from any thread

    const GUID& get_extension_guid() const override { return window_id; }
    void get_name(pfc::string_base& out) const override { out.set_string("Console"); }
    void get_category(pfc::string_base& out) const override { out.set_string("Panels"); }

    unsigned get_type() const override
    {
        /** In this case we are only of type type_panel */
        return ui_extension::type_panel;
    }

    uie::container_window_v3_config get_window_config() override
    {
        uie::container_window_v3_config config(L"{89A3759F-348A-4e3f-BF43-3D16BC059186}");
        config.window_styles |= WS_TABSTOP;
        config.class_styles = CS_DBLCLKS;
        config.class_cursor = nullptr;
        config.use_transparent_background = false;
        return config;
    }

    void get_config(stream_writer* writer, abort_callback& abort) const override;
    void set_config(stream_reader* reader, t_size p_size, abort_callback& abort) override;

    void get_menu_items(uie::menu_hook_t& p_hook) override;

    long get_ex_styles() const;
    void update_content();
    void update_content_throttled() noexcept;
    EdgeStyle get_edge_style() const { return m_edge_style; }
    void set_edge_style(EdgeStyle edge_style);
    TimestampMode get_timestamp_mode() const { return m_timestamp_mode; }
    void set_timestamp_mode(TimestampMode mode);
    void set_use_word_wrap(bool new_value);
    void set_use_transparent_background(bool new_value);

protected:
    static void s_clear();

    LRESULT on_message(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) override;
    void set_window_theme() const;
    void copy() const;
    void initialise_text_services();
    void update_text_services_word_wrap();
    void update_text_services_char_format();
    void append_text_services_text(wil::zwstring_view text);
    void set_page_size();
    void sync_scroll_position();
    void update_bottom_inset();

    inline static std::mutex s_mutex;
    inline static std::deque<Message> s_messages;
    inline static uint64_t s_next_message_id{};
    inline static std::vector<HWND> s_notify_list;
    inline static std::vector<service_ptr_t<ConsoleWindow>> s_windows;

    std::optional<uint64_t> m_last_processed_message_id{};
    wil::com_ptr<ITextServices> m_text_services;
    PShutdownTextServices m_shutdown_text_services{};
    wil::com_ptr<TextHost> m_text_host;
    wil::unique_hmodule m_msftedit_module;
    std::chrono::steady_clock::time_point m_last_update_time_point;
    bool m_timer_active{};
    EdgeStyle m_edge_style{cfg_last_edge_style.get_value()};
    TimestampMode m_timestamp_mode{cfg_last_timestamp_mode.get_value()};
    bool m_hide_trailing_newline{cfg_last_hide_trailing_newline.get_value()};
    bool m_use_word_wrap{cfg_last_use_word_wrap.get_value()};
    bool m_use_transparent_background{cfg_last_use_transparent_background.get_value()};
    RECT m_client_rect{};
    std::optional<cui::colours::helper> m_colours;
};
