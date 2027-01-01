module common;


public static const float PI = 3.141592653589793f;
public static const float HALF_PI = 1.5707963267948966f;
public static const float EPSILON = 1e-6;
public static const float INV_EPSILON = 1e6;

// Material properties
public static const uint kMatFlagAlphaMask = 1u << 0;
public static const uint kMatFlagClearcoat = 1u << 1;

// Matches render::RenderFeature.
public static const uint32_t FEATURE_CLEARCOAT = 1u << 0;
public static const uint32_t FEATURE_BASE_COLOR = 1u << 1;
public static const uint32_t FEATURE_NORMAL = 1u << 2;
public static const uint32_t FEATURE_METALLIC_ROUGHNESS = 1u << 3;
public static const uint32_t FEATURE_OCCLUSION = 1u << 4;
public static const uint32_t FEATURE_EMISSION = 1u << 5;
public static const uint32_t FEATURE_IBL = 1u << 6;
public static const uint32_t FEATURE_DIRECT_LIGHT = 1u << 7;
