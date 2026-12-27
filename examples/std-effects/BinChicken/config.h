#define PLUG_NAME "Bin Chicken"
#define PLUG_MFR "KoalateeAudio"
// galah_add_product() supplies both version macros from the studio archive's
// product.version; the fallback keeps the config valid when included directly.
#ifndef PLUG_VERSION_HEX
#define PLUG_VERSION_HEX 0x00000100
#endif
#ifndef PLUG_VERSION_STR
#define PLUG_VERSION_STR "0.1.0"
#endif
#define PLUG_UNIQUE_ID 'BnCk'
#define PLUG_MFR_ID 'KltA'
#define PLUG_URL_STR "https://koalatee.audio"
#define PLUG_EMAIL_STR "info@koalatee.audio"
#define PLUG_COPYRIGHT_STR "Copyright 2026 Koalatee Audio"
#define PLUG_CLASS_NAME BinChicken

#define BUNDLE_NAME "BinChicken"
#define BUNDLE_MFR "KoalateeAudio"
#define BUNDLE_DOMAIN "audio"

#define SHARED_RESOURCES_SUBPATH "BinChicken"

#define PLUG_CHANNEL_IO "1-1 1-2 2-2"

#define PLUG_LATENCY 0
#define PLUG_TYPE 0
#define PLUG_DOES_MIDI_IN 0
#define PLUG_DOES_MIDI_OUT 0
#define PLUG_DOES_MPE 0
#define PLUG_DOES_STATE_CHUNKS 1
#define PLUG_HAS_UI 1
#define PLUG_WIDTH 420
#define PLUG_HEIGHT 620
#define PLUG_FPS 60
#define PLUG_SHARED_RESOURCES 0
#define PLUG_HOST_RESIZE 0

#define AUV2_ENTRY BinChicken_Entry
#define AUV2_ENTRY_STR "BinChicken_Entry"
#define AUV2_FACTORY BinChicken_Factory
#define AUV2_VIEW_CLASS BinChicken_View
#define AUV2_VIEW_CLASS_STR "BinChicken_View"

#define AAX_TYPE_IDS 'BC01', 'BC02'
#define AAX_TYPE_IDS_AUDIOSUITE 'BCA1', 'BCA2'
#define AAX_PLUG_MFR_STR "KoalateeAudio"
#define AAX_PLUG_NAME_STR "Bin Chicken\nBNCK"
#define AAX_PLUG_CATEGORY_STR "Effect"
#define AAX_DOES_AUDIOSUITE 1

#define VST3_SUBCATEGORY "Fx"

#define CLAP_DESCRIPTION "Bin Chicken: boutique black-metal distortion"
#define CLAP_FEATURES "audio-effect", "distortion"

#define APP_NUM_CHANNELS 2
#define APP_N_VECTOR_WAIT 0
#define APP_MULT 1
#define APP_COPY_AUV3 0
#define APP_SIGNAL_VECTOR_SIZE 64

#define ROBOTO_FN "Roboto-Regular.ttf"
#define SPACEGROTESK_FN "space-grotesk-medium.ttf"
#define REMIXICON_FN "remixicon.ttf"
