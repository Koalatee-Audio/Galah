#define PLUG_NAME "ControlGallery"
#define PLUG_MFR "KoalateeAudio"
#define PLUG_VERSION_HEX 0x00010000
#define PLUG_VERSION_STR "0.1.0"
#define PLUG_UNIQUE_ID 'CtGl'
#define PLUG_MFR_ID 'KltA'
#define PLUG_URL_STR "https://koalatee.audio"
#define PLUG_EMAIL_STR "info@koalatee.audio"
#define PLUG_COPYRIGHT_STR "Copyright 2026 Koalatee Audio"
#define PLUG_CLASS_NAME ControlGallery

#define BUNDLE_NAME "ControlGallery"
#define BUNDLE_MFR "KoalateeAudio"
#define BUNDLE_DOMAIN "audio"

#define SHARED_RESOURCES_SUBPATH "ControlGallery"

// Output only: the gallery is silent and must not open an input device, so a
// mic is never monitored while you edit.
#define PLUG_CHANNEL_IO "0-2"

#define PLUG_LATENCY 0
#define PLUG_TYPE 0
#define PLUG_DOES_MIDI_IN 0
#define PLUG_DOES_MIDI_OUT 0
#define PLUG_DOES_MPE 0
#define PLUG_DOES_STATE_CHUNKS 0
#define PLUG_HAS_UI 1
#define PLUG_WIDTH 1400
#define PLUG_HEIGHT 900
#define PLUG_MIN_WIDTH 900
#define PLUG_MIN_HEIGHT 600
#define PLUG_FPS 60
#define PLUG_SHARED_RESOURCES 0
#define PLUG_HOST_RESIZE 1

#define APP_NUM_CHANNELS 2
#define APP_N_VECTOR_WAIT 0
#define APP_MULT 1
#define APP_COPY_AUV3 0
#define APP_SIGNAL_VECTOR_SIZE 64

#define ROBOTO_FN "Roboto-Regular.ttf"
#define IBMPLEXSANS_FN "ibm-plex-sans-medium.ttf"
#define SPACEGROTESK_FN "space-grotesk-medium.ttf"
#define REMIXICON_FN "remixicon.ttf"
#define FONTAUDIO_FN "fontaudio.ttf"
