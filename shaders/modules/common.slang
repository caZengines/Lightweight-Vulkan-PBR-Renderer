module common;


public static const float PI = 3.141592653589793f;
public static const float HALF_PI = 1.5707963267948966f;
public static const float EPSILON = 1e-6;
public static const float INV_EPSILON = 1e6;

// Material properties
public static const uint kMatFlagAlphaMask = 1u << 0;
public static const uint kMatFlagClearcoat = 1u << 1;

// Render Featrue
public static const uint32_t FEATURE_CLEARCOAT = 1u << 0;