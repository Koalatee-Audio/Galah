#define PLUG_NAME "Galah Loader Test"
#define PLUG_MFR "Koalatee Audio"
#ifndef PLUG_VERSION_HEX
#define PLUG_VERSION_HEX 0x00000100
#endif
#ifndef PLUG_VERSION_STR
#define PLUG_VERSION_STR "0.1.0"
#endif
#define PLUG_UNIQUE_ID 'GLLd'
#define PLUG_MFR_ID 'KltA'
#define PLUG_URL_STR "https://koalatee.audio"
#define PLUG_EMAIL_STR "info@koalatee.audio"
#define PLUG_COPYRIGHT_STR "Copyright 2026 Koalatee Audio"
#define PLUG_CLASS_NAME LoaderTest

#define BUNDLE_NAME "LoaderTest"
#define BUNDLE_MFR "Koalatee Audio"
#define BUNDLE_DOMAIN "audio"

#define SHARED_RESOURCES_SUBPATH "LoaderTest"

#define PLUG_CHANNEL_IO "1-1 1-2 2-2"

#define PLUG_LATENCY 0
#define PLUG_TYPE 0
#define PLUG_DOES_MIDI_IN 0
#define PLUG_DOES_MIDI_OUT 0
#define PLUG_DOES_MPE 0
#define PLUG_DOES_STATE_CHUNKS 1
#define PLUG_HAS_UI 1
#define PLUG_WIDTH 420
#define PLUG_HEIGHT 360
#define PLUG_FPS 60
#define PLUG_SHARED_RESOURCES 0
#define PLUG_HOST_RESIZE 0

#define AUV2_ENTRY LoaderTest_Entry
#define AUV2_ENTRY_STR "LoaderTest_Entry"
#define AUV2_FACTORY LoaderTest_Factory
#define AUV2_VIEW_CLASS LoaderTest_View
#define AUV2_VIEW_CLASS_STR "LoaderTest_View"

#define AAX_TYPE_IDS 'GL01', 'GL02'
#define AAX_TYPE_IDS_AUDIOSUITE 'GLA1', 'GLA2'
#define AAX_PLUG_MFR_STR "KoalateeAudio"
#define AAX_PLUG_NAME_STR "Galah Loader Test\nGLLD"
#define AAX_PLUG_CATEGORY_STR "Effect"
#define AAX_DOES_AUDIOSUITE 1

#define VST3_SUBCATEGORY "Fx"

#define CLAP_DESCRIPTION "Galah Loader Test: NAM and IR file selectors"
#define CLAP_FEATURES "audio-effect"

#define APP_NUM_CHANNELS 2
#define APP_N_VECTOR_WAIT 0
#define APP_MULT 1
#define APP_COPY_AUV3 0
#define APP_SIGNAL_VECTOR_SIZE 64

#define ROBOTO_FN "Roboto-Regular.ttf"
#define SPACEGROTESK_FN "space-grotesk-medium.ttf"
#define REMIXICON_FN "remixicon.ttf"
