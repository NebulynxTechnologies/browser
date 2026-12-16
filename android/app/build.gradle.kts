plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}

android {
    namespace = "com.nebulynx.lynxion"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.nebulynx.lynxion"
        minSdk = 26
        targetSdk = 35
        versionCode = 200
        versionName = "0.2.0"
    }

    flavorDimensions += "distribution"
    productFlavors {
        create("foss") {
            dimension = "distribution"
            buildConfigField("boolean", "ENABLE_IN_APP_UPDATER", "true")
            buildConfigField("String", "APK_RELEASE_ASSET_NAME", "\"browser-foss-release.apk\"")
        }
        create("obtain") {
            dimension = "distribution"
            buildConfigField("boolean", "ENABLE_IN_APP_UPDATER", "false")
            buildConfigField("String", "APK_RELEASE_ASSET_NAME", "\"browser-obtain-release.apk\"")
        }
    }

    applicationVariants.all {
        val variant = this
        variant.outputs.configureEach {
            val outImpl = this as? com.android.build.gradle.internal.api.BaseVariantOutputImpl
            outImpl?.outputFileName = "browser-${variant.flavorName}-${variant.buildType.name}.apk"
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            proguardFiles(
                getDefaultProguardFile("proguard-android-optimize.txt"),
                "proguard-rules.pro"
            )
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    buildFeatures {
        viewBinding = true
        compose = true
        buildConfig = true
    }

    lint {
        disable += "NullSafeMutableLiveData"
        checkReleaseBuilds = false
    }

    packaging {
        jniLibs {
            useLegacyPackaging = true
        }
    }
}

kotlin {
    compilerOptions {
        jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17)
    }
}

dependencies {
    implementation("androidx.core:core-ktx:1.15.0")
    implementation("androidx.appcompat:appcompat:1.7.0")
    implementation("com.google.android.material:material:1.12.0")
    implementation("androidx.constraintlayout:constraintlayout:2.2.0")
    implementation("androidx.recyclerview:recyclerview:1.3.2")
    implementation("androidx.window:window:1.3.0")
    implementation("androidx.lifecycle:lifecycle-runtime-ktx:2.8.7")
    implementation("androidx.activity:activity-compose:1.10.1")
    implementation("androidx.compose.foundation:foundation:1.10.3")
    implementation("androidx.compose.ui:ui:1.10.3")
    implementation("androidx.compose.ui:ui-graphics:1.10.3")
    implementation("androidx.compose.material3:material3:1.4.0")
    implementation("androidx.compose.material:material-ripple:1.10.3")
    implementation("io.github.kyant0:backdrop:1.0.4")
    implementation("dev.rikka.shizuku:api:13.1.5")
    implementation("dev.rikka.shizuku:provider:13.1.5")
    implementation("org.mozilla.geckoview:geckoview-omni:138.0.20250517143237")
}
