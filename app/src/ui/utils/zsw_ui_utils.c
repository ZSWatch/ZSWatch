/*
 * This file is part of ZSWatch project <https://github.com/zswatch/>.
 * Copyright (c) 2025 ZSWatch Project.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, version 3.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include "utils/zsw_ui_utils.h"
#include "ble/ble_ancs.h"
#include "managers/zsw_notification_manager.h"
#include <lvgl.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(zsw_ui_utils, LOG_LEVEL_WRN);

ZSW_LV_IMG_DECLARE(face_goog_20_61728_0);
ZSW_LV_IMG_DECLARE(face_goog_20_61728_1);
ZSW_LV_IMG_DECLARE(face_goog_20_61728_2);
ZSW_LV_IMG_DECLARE(face_goog_20_61728_3);
ZSW_LV_IMG_DECLARE(face_goog_20_61728_4);
ZSW_LV_IMG_DECLARE(face_goog_20_61728_5);
ZSW_LV_IMG_DECLARE(face_goog_20_61728_6);

static const void *battery_icons[] = {
    ZSW_LV_IMG_USE(face_goog_20_61728_0),
    ZSW_LV_IMG_USE(face_goog_20_61728_1),
    ZSW_LV_IMG_USE(face_goog_20_61728_2),
    ZSW_LV_IMG_USE(face_goog_20_61728_3),
    ZSW_LV_IMG_USE(face_goog_20_61728_4),
    ZSW_LV_IMG_USE(face_goog_20_61728_5),
    ZSW_LV_IMG_USE(face_goog_20_61728_6),
};

LV_IMG_DECLARE(stormy);
LV_IMG_DECLARE(snowy);
LV_IMG_DECLARE(rainy);
LV_IMG_DECLARE(snowy);
LV_IMG_DECLARE(foggy);
LV_IMG_DECLARE(sunny);
LV_IMG_DECLARE(partly_cloudy);
LV_IMG_DECLARE(cloudy);
LV_IMG_DECLARE(unknown);

ZSW_LV_IMG_DECLARE(ui_img_call_png);
ZSW_LV_IMG_DECLARE(ui_img_gadget_png);
ZSW_LV_IMG_DECLARE(ui_img_apple);
ZSW_LV_IMG_DECLARE(ui_img_mail_png);
ZSW_LV_IMG_DECLARE(ui_img_whatsapp_png);
ZSW_LV_IMG_DECLARE(ui_img_trash_png);
ZSW_LV_IMG_DECLARE(ui_img_homeassistant_png);
ZSW_LV_IMG_DECLARE(ui_img_discord_png);
ZSW_LV_IMG_DECLARE(ui_img_linkedin_png);
ZSW_LV_IMG_DECLARE(fb_messenger_logo);
ZSW_LV_IMG_DECLARE(reddit_logo);
ZSW_LV_IMG_DECLARE(notif_google);
ZSW_LV_IMG_DECLARE(notif_spotify);
ZSW_LV_IMG_DECLARE(notif_chatgpt);
ZSW_LV_IMG_DECLARE(notif_ntfy);
ZSW_LV_IMG_DECLARE(notif_play_store);
ZSW_LV_IMG_DECLARE(notif_chrome);
ZSW_LV_IMG_DECLARE(notif_photos);
ZSW_LV_IMG_DECLARE(notif_outlook);
ZSW_LV_IMG_DECLARE(notif_teams);
ZSW_LV_IMG_DECLARE(notif_google_news);
ZSW_LV_IMG_DECLARE(notif_ebay);
ZSW_LV_IMG_DECLARE(notif_bambu_handy);
ZSW_LV_IMG_DECLARE(notif_netflix);
ZSW_LV_IMG_DECLARE(notif_infomentor);
ZSW_LV_IMG_DECLARE(notif_sonos);
ZSW_LV_IMG_DECLARE(notif_facebook);
ZSW_LV_IMG_DECLARE(notif_tradera);
ZSW_LV_IMG_DECLARE(notif_ps_app);
ZSW_LV_IMG_DECLARE(notif_claude);
ZSW_LV_IMG_DECLARE(notif_wallet);
ZSW_LV_IMG_DECLARE(notif_blocket);
ZSW_LV_IMG_DECLARE(notif_fit);
ZSW_LV_IMG_DECLARE(youtube_logo);
ZSW_LV_IMG_DECLARE(sms_icon);
ZSW_LV_IMG_DECLARE(google_calendar_icon);

ZSW_LV_IMG_DECLARE(clear);
ZSW_LV_IMG_DECLARE(dense_drizzle);
ZSW_LV_IMG_DECLARE(dense_freezing_drizzle);
ZSW_LV_IMG_DECLARE(fog);
ZSW_LV_IMG_DECLARE(heavy_freezing_rain);
ZSW_LV_IMG_DECLARE(heavy_rain);
ZSW_LV_IMG_DECLARE(heavy_snowfall);
ZSW_LV_IMG_DECLARE(light_drizzle);
ZSW_LV_IMG_DECLARE(light_freezing_drizzle);
ZSW_LV_IMG_DECLARE(light_freezing_rain);
ZSW_LV_IMG_DECLARE(light_rain);
ZSW_LV_IMG_DECLARE(moderate_drizzle);
ZSW_LV_IMG_DECLARE(moderate_rain);
ZSW_LV_IMG_DECLARE(moderate_snowfall);
ZSW_LV_IMG_DECLARE(mostly_clear);
ZSW_LV_IMG_DECLARE(overcast);
ZSW_LV_IMG_DECLARE(partly_cloudy1);
ZSW_LV_IMG_DECLARE(rime_fog);
ZSW_LV_IMG_DECLARE(slight_snowfall);
ZSW_LV_IMG_DECLARE(snowflake);
ZSW_LV_IMG_DECLARE(thunderstorm_with_hail);
ZSW_LV_IMG_DECLARE(thunderstorm);

const lv_img_dsc_t *zsw_ui_utils_icon_from_weather_code(int code, lv_color_t *icon_color)
{
    zsw_weather_condition_t condition = zsw_weather_classify(code);
    *icon_color = lv_color_white();

    switch (condition.type) {
        case ZSW_WEATHER_THUNDER:
            *icon_color = lv_color_hex(0xD5DFE7);
            return &stormy;
        case ZSW_WEATHER_DRIZZLE:
            *icon_color = lv_color_hex(0xD5DFE7);
            return &cloudy;
        case ZSW_WEATHER_RAIN:
            *icon_color = lv_color_hex(0x5275A2);
            return &rainy;
        case ZSW_WEATHER_SNOW:
            return &snowy;
        case ZSW_WEATHER_FOG:
            *icon_color = lv_color_hex(0x5275A2);
            return &foggy;
        case ZSW_WEATHER_CLEAR:
            *icon_color = lv_color_hex(0xFBD92A);
            return &sunny;
        case ZSW_WEATHER_CLOUDS:
            if (condition.intensity > 1) {
                *icon_color = lv_color_hex(0xD5DFE7);
            }
            return condition.intensity < 3 ? &partly_cloudy : &cloudy;
        default:
            printk("Unhandled weather code: %d", code);
            return &unknown;
    }
}

const void *zsw_ui_utils_icon_from_wmo_weather_code(int code, lv_color_t *color, char **text)
{
    switch (code) {
        case 0: {
            *color = lv_color_hex(0xF1F1F1);
            *text = "Clear";
            return ZSW_LV_IMG_USE(clear);
            break;
        }
        case 1: {
            *color = lv_color_hex(0xE2E2E2);
            *text = "Mostly Clear";
            return ZSW_LV_IMG_USE(mostly_clear);
            break;
        }
        case 2: {
            *color = lv_color_hex(0xC6C6C6);
            *text = "Partly Cloudy";
            return ZSW_LV_IMG_USE(partly_cloudy1);
            break;
        }
        case 3: {
            *color = lv_color_hex(0xABABAB);
            *text = "Overcast";
            return ZSW_LV_IMG_USE(overcast);
            break;
        }
        case 45: {
            *color = lv_color_hex(0xA4ACBA);
            *text = "Fog";
            return ZSW_LV_IMG_USE(fog);
            break;
        }
        case 48: {
            *color = lv_color_hex(0x8891A4);
            *text = "Icy Fog";
            return ZSW_LV_IMG_USE(rime_fog);
            break;
        }
        case 51: {
            *color = lv_color_hex(0x3DECEB);
            *text = "Light Drizzle";
            return ZSW_LV_IMG_USE(light_drizzle);
            break;
        }
        case 53: {
            *color = lv_color_hex(0x0CCECE);
            *text = "Drizzle";
            return ZSW_LV_IMG_USE(moderate_drizzle);
            break;
        }
        case 55: {
            *color = lv_color_hex(0x0AB1B1);
            *text = "Heavy Drizzle";
            return ZSW_LV_IMG_USE(dense_drizzle);
            break;
        }
        case 80: {
            *color = lv_color_hex(0x9BCCFD);
            *text = "Light Showers";
            return ZSW_LV_IMG_USE(light_rain);
            break;
        }
        case 81: {
            *color = lv_color_hex(0x51B4FF);
            *text = "Showers";
            return ZSW_LV_IMG_USE(moderate_rain);
            break;
        }
        case 82: {
            *color = lv_color_hex(0x029AE8);
            *text = "Heavy Showers";
            return ZSW_LV_IMG_USE(heavy_rain);
            break;
        }
        case 61: {
            *color = lv_color_hex(0xBFC3FA);
            *text = "Light Rain";
            return ZSW_LV_IMG_USE(light_rain);
            break;
        }
        case 63: {
            *color = lv_color_hex(0x9CA7FA);
            *text = "Rain";
            return ZSW_LV_IMG_USE(moderate_rain);
            break;
        }
        case 65: {
            *color = lv_color_hex(0x748BF8);
            *text = "Heavy Rain";
            return ZSW_LV_IMG_USE(heavy_rain);
            break;
        }
        case 56: {
            *color = lv_color_hex(0xD3BFE8);
            *text = "Light Freezing Drizzle";
            return ZSW_LV_IMG_USE(light_freezing_drizzle);
            break;
        }
        case 57: {
            *color = lv_color_hex(0xA780D4);
            *text = "Freezing Drizzle";
            return ZSW_LV_IMG_USE(dense_freezing_drizzle);
            break;
        }
        case 66: {
            *color = lv_color_hex(0xCAC1EE);
            *text = "Light Freezing Rain";
            return ZSW_LV_IMG_USE(light_freezing_rain);
            break;
        }
        case 67: {
            *color = lv_color_hex(0x9486E1);
            *text = "Freezing Rain";
            return ZSW_LV_IMG_USE(heavy_freezing_rain);
            break;
        }
        case 71: {
            *color = lv_color_hex(0xF9B1D8);
            *text = "Light Snow";
            return ZSW_LV_IMG_USE(slight_snowfall);
            break;
        }
        case 73: {
            *color = lv_color_hex(0xF983C7);
            *text = "Snow";
            return ZSW_LV_IMG_USE(moderate_snowfall);
            break;
        }
        case 75: {
            *color = lv_color_hex(0xF748B7);
            *text = "Heavy Snow";
            return ZSW_LV_IMG_USE(heavy_snowfall);
            break;
        }
        case 77: {
            *color = lv_color_hex(0xE7B6EE);
            *text = "Snow Grains";
            return ZSW_LV_IMG_USE(snowflake);
            break;
        }
        case 85: {
            *color = lv_color_hex(0xE7B6EE);
            *text = "Light Snow Showers";
            return ZSW_LV_IMG_USE(slight_snowfall);
            break;
        }
        case 86: {
            *color = lv_color_hex(0xCD68E0);
            *text = "Snow Showers";
            return ZSW_LV_IMG_USE(heavy_snowfall);
            break;

            case 95: {
                *color = lv_color_hex(0x525F7A);
                *text = "Thunderstorm";
                return ZSW_LV_IMG_USE(thunderstorm);
                break;
            }
            case 96: {
                *color = lv_color_hex(0x3D475C);
                *text = "Light T-storm w/ Hail";
                return ZSW_LV_IMG_USE(thunderstorm_with_hail);
                break;
            }
            case 99: {
                *color = lv_color_hex(0x2A3140);
                *text = "T-storm w/ Hail";
                return ZSW_LV_IMG_USE(thunderstorm_with_hail);
                break;
            }
        }
    }
    return NULL;
}

const void *zsw_ui_utils_icon_from_notification(zsw_notification_src_t src)
{
    switch (src) {
        case NOTIFICATION_SRC_FB_MESSENGER:
            return ZSW_LV_IMG_USE(fb_messenger_logo);
        case NOTIFICATION_SRC_COMMON_MESSENGER:
            return ZSW_LV_IMG_USE(sms_icon);
        case NOTIFICATION_SRC_WHATSAPP:
            return ZSW_LV_IMG_USE(ui_img_whatsapp_png);
        case NOTIFICATION_SRC_DISCORD:
            return ZSW_LV_IMG_USE(ui_img_discord_png);
        case NOTIFICATION_SRC_GMAIL:
            return ZSW_LV_IMG_USE(ui_img_mail_png);
        case NOTIFICATION_SRC_COMMON_MAIL:
            return ZSW_LV_IMG_USE(ui_img_mail_png);
        case NOTIFICATION_SRC_HOME_ASSISTANT:
            return ZSW_LV_IMG_USE(ui_img_homeassistant_png);
        case NOTIFICATION_SRC_LINKEDIN:
            return ZSW_LV_IMG_USE(ui_img_linkedin_png);
        case NOTIFICATION_SRC_REDDIT:
            return ZSW_LV_IMG_USE(reddit_logo);
        case NOTIFICATION_SRC_YOUTUBE:
            return ZSW_LV_IMG_USE(youtube_logo);
        case NOTIFICATION_SRC_CALENDAR:
            return ZSW_LV_IMG_USE(google_calendar_icon);
        case NOTIFICATION_SRC_GOOGLE:
            return ZSW_LV_IMG_USE(notif_google);
        case NOTIFICATION_SRC_SPOTIFY:
            return ZSW_LV_IMG_USE(notif_spotify);
        case NOTIFICATION_SRC_CHATGPT:
            return ZSW_LV_IMG_USE(notif_chatgpt);
        case NOTIFICATION_SRC_NTFY:
            return ZSW_LV_IMG_USE(notif_ntfy);
        case NOTIFICATION_SRC_PLAY_STORE:
            return ZSW_LV_IMG_USE(notif_play_store);
        case NOTIFICATION_SRC_CHROME:
            return ZSW_LV_IMG_USE(notif_chrome);
        case NOTIFICATION_SRC_PHOTOS:
            return ZSW_LV_IMG_USE(notif_photos);
        case NOTIFICATION_SRC_OUTLOOK:
            return ZSW_LV_IMG_USE(notif_outlook);
        case NOTIFICATION_SRC_TEAMS:
            return ZSW_LV_IMG_USE(notif_teams);
        case NOTIFICATION_SRC_GOOGLE_NEWS:
            return ZSW_LV_IMG_USE(notif_google_news);
        case NOTIFICATION_SRC_EBAY:
            return ZSW_LV_IMG_USE(notif_ebay);
        case NOTIFICATION_SRC_BAMBU_HANDY:
            return ZSW_LV_IMG_USE(notif_bambu_handy);
        case NOTIFICATION_SRC_NETFLIX:
            return ZSW_LV_IMG_USE(notif_netflix);
        case NOTIFICATION_SRC_INFOMENTOR:
            return ZSW_LV_IMG_USE(notif_infomentor);
        case NOTIFICATION_SRC_SONOS:
            return ZSW_LV_IMG_USE(notif_sonos);
        case NOTIFICATION_SRC_FACEBOOK:
            return ZSW_LV_IMG_USE(notif_facebook);
        case NOTIFICATION_SRC_TRADERA:
            return ZSW_LV_IMG_USE(notif_tradera);
        case NOTIFICATION_SRC_PS_APP:
            return ZSW_LV_IMG_USE(notif_ps_app);
        case NOTIFICATION_SRC_CLAUDE:
            return ZSW_LV_IMG_USE(notif_claude);
        case NOTIFICATION_SRC_WALLET:
            return ZSW_LV_IMG_USE(notif_wallet);
        case NOTIFICATION_SRC_BLOCKET:
            return ZSW_LV_IMG_USE(notif_blocket);
        case NOTIFICATION_SRC_FIT:
            return ZSW_LV_IMG_USE(notif_fit);
        default:
#ifdef CONFIG_BT_ANCS_CLIENT
            if (ble_ancs_present()) {
                return ZSW_LV_IMG_USE(ui_img_apple);
            } else {
#else
            {
#endif
                return ZSW_LV_IMG_USE(ui_img_gadget_png);
            }
    }
}

const char *zsw_ui_utils_source_from_notification(zsw_notification_src_t src)
{
    switch (src) {
        case NOTIFICATION_SRC_FB_MESSENGER:
            return "Messenger";
        case NOTIFICATION_SRC_COMMON_MESSENGER:
            return "Messages";
        case NOTIFICATION_SRC_WHATSAPP:
            return "WhatsApp";
        case NOTIFICATION_SRC_DISCORD:
            return "Discord";
        case NOTIFICATION_SRC_GMAIL:
            return "Gmail";
        case NOTIFICATION_SRC_COMMON_MAIL:
            return "Mail";
        case NOTIFICATION_SRC_HOME_ASSISTANT:
            return "Home Assistant";
        case NOTIFICATION_SRC_LINKEDIN:
            return "LinkedIn";
        case NOTIFICATION_SRC_REDDIT:
            return "Reddit";
        case NOTIFICATION_SRC_YOUTUBE:
            return "YouTube";
        case NOTIFICATION_SRC_CALENDAR:
            return "Calendar";
        case NOTIFICATION_SRC_GOOGLE:
            return "Google";
        case NOTIFICATION_SRC_SPOTIFY:
            return "Spotify";
        case NOTIFICATION_SRC_CHATGPT:
            return "ChatGPT";
        case NOTIFICATION_SRC_NTFY:
            return "ntfy";
        case NOTIFICATION_SRC_PLAY_STORE:
            return "Play Store";
        case NOTIFICATION_SRC_CHROME:
            return "Chrome";
        case NOTIFICATION_SRC_PHOTOS:
            return "Photos";
        case NOTIFICATION_SRC_OUTLOOK:
            return "Outlook";
        case NOTIFICATION_SRC_TEAMS:
            return "Teams";
        case NOTIFICATION_SRC_GOOGLE_NEWS:
            return "Google News";
        case NOTIFICATION_SRC_EBAY:
            return "eBay";
        case NOTIFICATION_SRC_BAMBU_HANDY:
            return "Bambu Handy";
        case NOTIFICATION_SRC_NETFLIX:
            return "Netflix";
        case NOTIFICATION_SRC_INFOMENTOR:
            return "InfoMentor";
        case NOTIFICATION_SRC_SONOS:
            return "Sonos";
        case NOTIFICATION_SRC_FACEBOOK:
            return "Facebook";
        case NOTIFICATION_SRC_TRADERA:
            return "Tradera";
        case NOTIFICATION_SRC_PS_APP:
            return "PS App";
        case NOTIFICATION_SRC_CLAUDE:
            return "Claude";
        case NOTIFICATION_SRC_WALLET:
            return "Google Wallet";
        case NOTIFICATION_SRC_BLOCKET:
            return "Blocket";
        case NOTIFICATION_SRC_FIT:
            return "Fit";
        default:
            return "Unknown";
    }
}

void zsw_ui_utils_seconds_to_day_hour_min(int seconds, int *days, int *hours, int *minutes)
{
    *days = seconds / (24 * 3600);
    seconds = seconds % (24 * 3600);
    *hours = seconds / 3600;
    seconds = seconds % 3600;
    *minutes = seconds / 60;
}

const void *zsw_ui_utils_battery_icon(int percent)
{
    int idx;

    if (percent <= 10) {
        idx = 0;
    } else if (percent <= 20) {
        idx = 1;
    } else if (percent <= 40) {
        idx = 2;
    } else if (percent <= 60) {
        idx = 3;
    } else if (percent <= 80) {
        idx = 4;
    } else if (percent <= 90) {
        idx = 5;
    } else {
        idx = 6;
    }
    return battery_icons[idx];
}

const char *zsw_ui_utils_day_name(int day_of_week)
{
    static const char *const names[] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};

    if (day_of_week < 0 || day_of_week > 6) {
        return "???";
    }
    return names[day_of_week];
}

const char *zsw_ui_utils_month_name(int month)
{
    static const char *const names[] = {
        "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
        "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"
    };

    if (month < 0 || month > 11) {
        return "???";
    }
    return names[month];
}

lv_obj_t *zsw_ui_utils_create_icon(lv_obj_t *parent, const void *src, int32_t size, lv_color_t color)
{
    lv_obj_t *icon = lv_image_create(parent);
    lv_image_set_src(icon, src);
    lv_obj_set_size(icon, size, size);
    lv_image_set_inner_align(icon, LV_IMAGE_ALIGN_CONTAIN);
    lv_obj_set_style_image_recolor(icon, color, 0);
    lv_obj_set_style_image_recolor_opa(icon, LV_OPA_COVER, 0);
    lv_obj_clear_flag(icon, LV_OBJ_FLAG_CLICKABLE);
    return icon;
}
