idf_component_register(SRCS
    neopixels_drv.cpp
    neopixels_app.cpp
    #neopixels_audio.cpp
    animations.cpp
    collections.cpp
    math_utils.cpp
    value_animation.cpp
    RandomWalkAnimation.cpp
    DigitalRainAnimation.cpp
    FireAnimation.cpp
    ParticlesAnimation.cpp
    Grid2D.cpp
    FieldAnimations.cpp
    ScrollAnimation.cpp
    font_data.cpp
    power_limit.cpp
INCLUDE_DIRS "include"
    REQUIRES driver esp_event
)
