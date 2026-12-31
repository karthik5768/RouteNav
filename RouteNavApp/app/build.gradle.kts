plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

android {
    namespace = "com.routenav"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.routenav"
        minSdk = 26
        targetSdk = 35
        versionCode = 1
        versionName = "1.0"
    }

    buildTypes {
        release {
            isMinifyEnabled = false
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions {
        jvmTarget = "17"
    }
}

// The Mapbox Maps SDK draws the route map on the main screen. Everything else is plain Android.
dependencies {
    implementation("com.mapbox.maps:android-ndk27:11.37.1")
    implementation("androidx.activity:activity:1.6.0")
}
