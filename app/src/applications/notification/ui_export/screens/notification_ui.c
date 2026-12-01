#include <time.h>
#include <stdio.h>

#include "../notification_ui.h"
#include "ui/zsw_ui.h"
#include "ui/zsw_ui_theme.h"
#include "ui/zsw_ui_widgets.h"

ZSW_LV_IMG_DECLARE(mic_icon);

static on_notification_remove_cb_t notification_removed_callback;
static on_notification_open_cb_t notification_open_callback;
static lv_obj_t *main_page;
static lv_obj_t *empty_label;
static lv_timer_t *timer;
static active_notification_t active_notifications[ZSW_NOTIFICATION_MGR_MAX_STORED];

/** @brief          Convert a time in seconds to a age string.
 *  @param delta    Time in seconds
 *  @param buf      Pointer to output buffer
*/
static void notification_delta2char(uint32_t delta, char *buf)
{
    uint32_t minutes = (delta % 3600) / 60;
    uint32_t hours = (delta % 86400) / 3600;
    uint32_t days = (delta % (86400 * 30)) / 86400;

    if (days > 0) {
        sprintf(buf, "%u d", days);
    } else if (hours > 0) {
        sprintf(buf, "%u h", hours);
    } else if (minutes > 0) {
        sprintf(buf, "%u min", minutes);
    } else {
        sprintf(buf, "Now");
    }
}

static bool any_notifiction(void)
{
    for (uint32_t i = 0; i < ZSW_NOTIFICATION_MGR_MAX_STORED; i++) {
        if (active_notifications[i].used) {
            return true;
        }
    }
    return false;
}

/** @brief
 *  @param timer
*/
static void label_on_timer_callback(lv_timer_t *timer)
{
    char buf[16];
    uint32_t delta;

    for (uint32_t i = 0; i < ZSW_NOTIFICATION_MGR_MAX_STORED; i++) {
        // Make sure that the notification exists and prevent exceptions because of a fragmented array.
        if ((active_notifications[i].panel != NULL) && (active_notifications[i].deltaLabel != NULL)) {
            delta = time(NULL) - active_notifications[i].timestamp;
            notification_delta2char(delta, buf);

            lv_label_set_text(active_notifications[i].deltaLabel, buf);
        }
    }
}

/** @brief
 *  @param event
*/
static void notification_on_long_pressed_callback(lv_event_t *event)
{
    uint32_t id;

    id = (uint32_t)(uintptr_t)lv_event_get_user_data(event);

    for (uint32_t i = 0; i < ZSW_NOTIFICATION_MGR_MAX_STORED; i++) {
        if (active_notifications[i].used && (active_notifications[i].id == id)) {
            notification_removed_callback(id);
            break;
        }
    }

    if (!any_notifiction()) {
        lv_obj_clear_flag(empty_label, LV_OBJ_FLAG_HIDDEN);
    }
}

/** @brief  A tap shows the whole notification, with Reply when the phone can send one.
 *  @param event
*/
static void notification_on_short_clicked_callback(lv_event_t *event)
{
    notification_open_callback((uint32_t)(uintptr_t)lv_event_get_user_data(event));
}

/** @brief
 *  @param parent
 *  @param not
 *  @param group
*/
static void build_notification_entry(lv_obj_t *parent, const zsw_not_mngr_notification_t *not, lv_group_t *group)
{
    lv_obj_t *ui_Panel;
    lv_obj_t *ui_LabelSource;
    lv_obj_t *ui_LabelTimeDelta;
    lv_obj_t *ui_ImageIcon;
    lv_obj_t *ui_LabelHeader;
    lv_obj_t *ui_LabelBody;

    uint32_t index;

    const void *image_source;
    const char *source;
    char buf[16];

    // Look for a free location for the notification.
    // TODO: Make me better
    index = 0xFFFFFFFF;
    for (uint32_t i = 0; i < ZSW_NOTIFICATION_MGR_MAX_STORED; i++) {
        if (!active_notifications[i].used) {
            index = i;

            break;
        }
    }

    if (index == 0xFFFFFFFF) {
        return;
    }

    image_source = zsw_ui_utils_icon_from_notification(not->src);
    source = zsw_ui_utils_source_from_notification(not->src);

    ui_Panel = lv_obj_create(parent);
    lv_obj_remove_style_all(ui_Panel);
    lv_obj_set_width(ui_Panel, 200);
    lv_obj_set_height(ui_Panel, 96);
    lv_obj_set_align(ui_Panel, LV_ALIGN_CENTER);
    lv_obj_clear_flag(ui_Panel, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_set_style_radius(ui_Panel, 22, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui_Panel, ZSW_COLOR_SURFACE, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui_Panel, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(ui_Panel, ZSW_COLOR_SURFACE_HIGH, LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_add_event_cb(ui_Panel, notification_on_long_pressed_callback, LV_EVENT_LONG_PRESSED, (void *)(uintptr_t)not->id);
    lv_obj_add_event_cb(ui_Panel, notification_on_short_clicked_callback, LV_EVENT_SHORT_CLICKED,
                        (void *)(uintptr_t)not->id);

    ui_LabelSource = lv_label_create(ui_Panel);
    lv_obj_set_width(ui_LabelSource, LV_SIZE_CONTENT);
    lv_obj_set_height(ui_LabelSource, LV_SIZE_CONTENT);
    lv_obj_set_x(ui_LabelSource, 36);
    lv_obj_set_y(ui_LabelSource, -30);
    lv_obj_set_align(ui_LabelSource, LV_ALIGN_LEFT_MID);
    lv_label_set_text(ui_LabelSource, source);
    lv_obj_clear_flag(ui_LabelSource, LV_OBJ_FLAG_PRESS_LOCK | LV_OBJ_FLAG_CLICK_FOCUSABLE | LV_OBJ_FLAG_GESTURE_BUBBLE |
                      LV_OBJ_FLAG_SNAPPABLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ELASTIC | LV_OBJ_FLAG_SCROLL_MOMENTUM |
                      LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_set_style_text_color(ui_LabelSource, ZSW_COLOR_TEXT_DIM, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui_LabelSource, ZSW_FONT_CAPTION, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui_LabelSource, 255, LV_PART_MAIN | LV_STATE_DEFAULT);

    ui_LabelTimeDelta = lv_label_create(ui_Panel);
    lv_obj_set_width(ui_LabelTimeDelta, LV_SIZE_CONTENT);
    lv_obj_set_height(ui_LabelTimeDelta, LV_SIZE_CONTENT);
    lv_obj_set_x(ui_LabelTimeDelta, -14);
    lv_obj_set_y(ui_LabelTimeDelta, -30);
    lv_obj_set_align(ui_LabelTimeDelta, LV_ALIGN_RIGHT_MID);

    notification_delta2char(time(NULL) - not->timestamp, buf);
    lv_label_set_text(ui_LabelTimeDelta, buf);

    lv_obj_clear_flag(ui_LabelTimeDelta,
                      LV_OBJ_FLAG_PRESS_LOCK | LV_OBJ_FLAG_CLICK_FOCUSABLE | LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_SNAPPABLE |
                      LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ELASTIC | LV_OBJ_FLAG_SCROLL_MOMENTUM | LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_set_style_text_color(ui_LabelTimeDelta, ZSW_COLOR_TEXT_DIM, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui_LabelTimeDelta, ZSW_FONT_CAPTION, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui_LabelTimeDelta, 255, LV_PART_MAIN | LV_STATE_DEFAULT);

    active_notifications[index].panel = ui_Panel;
    active_notifications[index].deltaLabel = ui_LabelTimeDelta;
    active_notifications[index].used = true;
    active_notifications[index].id = not->id;
    active_notifications[index].timestamp = not->timestamp;

    // Tapping opens the notification, where it can be answered.
    if (not->can_reply && IS_ENABLED(CONFIG_ZSW_NOTIFICATION_REPLY)) {
        lv_obj_t *ui_ImageReply = zsw_ui_utils_create_icon(ui_Panel, ZSW_LV_IMG_USE(mic_icon), 16, ZSW_COLOR_ACCENT);
        lv_obj_set_align(ui_ImageReply, LV_ALIGN_CENTER);
        lv_obj_set_pos(ui_ImageReply, 42, -30);
    }

    ui_ImageIcon = lv_img_create(ui_Panel);
    lv_obj_set_width(ui_ImageIcon, 16);
    lv_obj_set_height(ui_ImageIcon, 16);
    lv_obj_set_x(ui_ImageIcon, 14);
    lv_obj_set_y(ui_ImageIcon, -30);
    lv_obj_set_align(ui_ImageIcon, LV_ALIGN_LEFT_MID);
    lv_img_set_src(ui_ImageIcon, image_source);
    lv_obj_clear_flag(ui_ImageIcon, LV_OBJ_FLAG_PRESS_LOCK | LV_OBJ_FLAG_CLICK_FOCUSABLE | LV_OBJ_FLAG_GESTURE_BUBBLE |
                      LV_OBJ_FLAG_SNAPPABLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ELASTIC | LV_OBJ_FLAG_SCROLL_MOMENTUM |
                      LV_OBJ_FLAG_SCROLL_CHAIN);

    ui_LabelHeader = lv_label_create(ui_Panel);
    lv_obj_set_width(ui_LabelHeader, 172);
    lv_obj_set_height(ui_LabelHeader, LV_SIZE_CONTENT);
    lv_obj_set_x(ui_LabelHeader, 0);
    lv_obj_set_y(ui_LabelHeader, -8);
    lv_obj_set_align(ui_LabelHeader, LV_ALIGN_CENTER);
    lv_label_set_text(ui_LabelHeader, not->sender);
    lv_label_set_long_mode(ui_LabelHeader, LV_LABEL_LONG_DOT);
    lv_obj_clear_flag(ui_LabelHeader, LV_OBJ_FLAG_PRESS_LOCK | LV_OBJ_FLAG_CLICK_FOCUSABLE | LV_OBJ_FLAG_GESTURE_BUBBLE |
                      LV_OBJ_FLAG_SNAPPABLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ELASTIC | LV_OBJ_FLAG_SCROLL_MOMENTUM |
                      LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_set_style_text_color(ui_LabelHeader, ZSW_COLOR_TEXT, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui_LabelHeader, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui_LabelHeader, ZSW_FONT_TEXT,
                               LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_base_dir(ui_LabelHeader, LV_BASE_DIR_AUTO, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui_LabelHeader, LV_TEXT_ALIGN_AUTO, LV_PART_MAIN | LV_STATE_DEFAULT);

    ui_LabelBody = lv_label_create(ui_Panel);
    lv_obj_set_width(ui_LabelBody, 172);
    lv_obj_set_height(ui_LabelBody, 2 * lv_font_get_line_height(ZSW_FONT_TEXT));
    lv_obj_set_x(ui_LabelBody, 0);
    lv_obj_set_y(ui_LabelBody, 21);
    lv_obj_set_align(ui_LabelBody, LV_ALIGN_CENTER);
    lv_label_set_text(ui_LabelBody, not->body);
    // Two lines ending in dots. A scrolling label would keep every entry redrawing, a tap shows it all.
    lv_label_set_long_mode(ui_LabelBody, LV_LABEL_LONG_DOT);
    lv_obj_clear_flag(ui_LabelBody, LV_OBJ_FLAG_PRESS_LOCK | LV_OBJ_FLAG_CLICK_FOCUSABLE | LV_OBJ_FLAG_GESTURE_BUBBLE |
                      LV_OBJ_FLAG_SNAPPABLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ELASTIC | LV_OBJ_FLAG_SCROLL_MOMENTUM |
                      LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_set_style_text_color(ui_LabelBody, ZSW_COLOR_TEXT_DIM, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(ui_LabelBody, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui_LabelBody, ZSW_FONT_TEXT,
                               LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_base_dir(ui_LabelBody, LV_BASE_DIR_AUTO, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ui_LabelBody, LV_TEXT_ALIGN_AUTO, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_left(ui_LabelBody, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_right(ui_LabelBody, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_top(ui_LabelBody, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_bottom(ui_LabelBody, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    // Remove the cursor and the highlighting (visible for the first entry).
    lv_obj_clear_state(ui_LabelBody, LV_STATE_CHECKED | LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY);
}

static lv_obj_t *create_empty_view(lv_obj_t *parent)
{
    lv_obj_t *view = lv_obj_create(parent);
    lv_obj_remove_style_all(view);
    lv_obj_set_size(view, LV_PCT(100), LV_PCT(100));
    lv_obj_clear_flag(view, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(view, ZSW_COLOR_BG, 0);
    lv_obj_set_style_bg_opa(view, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(view, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(view, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(view, 6, 0);
    zsw_ui_glow_create(view, ZSW_COLOR_ACCENT);

    lv_obj_t *badge = lv_obj_create(view);
    lv_obj_remove_style_all(badge);
    lv_obj_set_size(badge, 76, 76);
    lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(badge, ZSW_COLOR_SURFACE, 0);
    lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(badge, ZSW_COLOR_ACCENT, 0);
    lv_obj_set_style_border_opa(badge, LV_OPA_40, 0);
    lv_obj_set_style_border_width(badge, 2, 0);
    lv_obj_set_style_margin_bottom(badge, 8, 0);
    lv_obj_clear_flag(badge, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_center(zsw_ui_label_create(badge, LV_SYMBOL_BELL, ZSW_FONT_HEADLINE, ZSW_COLOR_ACCENT));

    lv_obj_t *title = zsw_ui_label_create(view, "All caught up", ZSW_FONT_TITLE, ZSW_COLOR_TEXT);
    lv_obj_t *hint = zsw_ui_label_create(view, "New notifications from\nyour phone show up here", ZSW_FONT_CAPTION,
                                         ZSW_COLOR_TEXT_DIM);

    zsw_ui_slide_in(badge, 0);
    zsw_ui_slide_in(title, 60);
    zsw_ui_slide_in(hint, 120);

    return view;
}

void notifications_ui_page_init(on_notification_remove_cb_t not_removed_cb, on_notification_open_cb_t not_open_cb)
{
    notification_removed_callback = not_removed_cb;
    notification_open_callback = not_open_cb;
    memset(active_notifications, 0, sizeof(active_notifications));
}

void notifications_ui_page_create(lv_obj_t *parent, lv_group_t *group)
{
    main_page = lv_obj_create(parent);
    lv_obj_remove_style_all(main_page);
    lv_obj_set_scrollbar_mode(main_page, LV_SCROLLBAR_MODE_OFF);

    lv_obj_set_size(main_page, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(main_page, ZSW_COLOR_BG, 0);
    lv_obj_set_style_bg_opa(main_page, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_row(main_page, 8, 0);
    lv_obj_set_flex_align(main_page, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_center(main_page);

    lv_obj_set_flex_flow(main_page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(main_page, LV_DIR_VER);
    lv_obj_set_scroll_snap_y(main_page, LV_SCROLL_SNAP_CENTER);
    lv_obj_set_scrollbar_mode(main_page, LV_SCROLLBAR_MODE_OFF);

    empty_label = create_empty_view(parent);

    /*
        ui_ImgButtonClearAll = lv_imgbtn_create(lv_obj_create(parent));
        lv_imgbtn_set_src(ui_ImgButtonClearAll, LV_IMGBTN_STATE_RELEASED, NULL, &ui_img_trash_png, NULL);
        lv_imgbtn_set_src(ui_ImgButtonClearAll, LV_IMGBTN_STATE_PRESSED, NULL, &ui_img_trash_png, NULL);
        lv_obj_set_width(ui_ImgButtonClearAll, 32);
        lv_obj_set_height(ui_ImgButtonClearAll, 32);
        lv_obj_align(ui_ImgButtonClearAll, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_align(ui_ImgButtonClearAll, LV_ALIGN_CENTER);
        lv_obj_clear_flag(ui_ImgButtonClearAll, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_O
        BJ_FLAG_SNAPPABLE);
        lv_obj_add_event_cb(ui_ImgButtonClearAll, on_ImgButtonClearAll_clicked, LV_EVENT_PRESSED, NULL);
    */

    // Update the notifications position manually firt time.
    lv_obj_send_event(main_page, LV_EVENT_SCROLL, NULL);

    timer = lv_timer_create(label_on_timer_callback, 5000UL, NULL);
}

void notifications_ui_page_close(void)
{
    if (timer != NULL) {
        lv_timer_del(timer);
    }

    lv_obj_del(main_page);
    lv_obj_del(empty_label);
    main_page = NULL;
    timer = NULL;
}

void notifications_ui_add_notification(const zsw_not_mngr_notification_t *not, lv_group_t *group)
{
    if (main_page == NULL) {
        return;
    }

    if (!lv_obj_has_flag(empty_label, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_add_flag(empty_label, LV_OBJ_FLAG_HIDDEN);
    }

    build_notification_entry(main_page, not, group);
    lv_obj_scroll_to_view(lv_obj_get_child(main_page, -1), LV_ANIM_ON);
    lv_obj_update_layout(main_page);
}

void notifications_ui_remove_notification(uint32_t id)
{
    if (main_page == NULL) {
        return;
    }

    for (uint32_t i = 0; i < ZSW_NOTIFICATION_MGR_MAX_STORED; i++) {
        if (active_notifications[i].used && (active_notifications[i].id == id)) {
            lv_obj_add_flag(active_notifications[i].panel, LV_OBJ_FLAG_HIDDEN);
            lv_obj_del(active_notifications[i].panel);
            active_notifications[i].panel = NULL;
            active_notifications[i].deltaLabel = NULL;
            active_notifications[i].used = false;
            if (lv_obj_get_child(main_page, -1)) {
                lv_obj_scroll_to_view(lv_obj_get_child(main_page, -1), LV_ANIM_ON);
            }
            lv_obj_update_layout(main_page);

            break;
        }
    }

    if (!any_notifiction()) {
        lv_obj_clear_flag(empty_label, LV_OBJ_FLAG_HIDDEN);
    }
}