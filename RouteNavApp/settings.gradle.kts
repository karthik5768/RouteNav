pluginManagement {
    repositories {
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}
dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        mavenCentral()
        // Mapbox Maps SDK. If Gradle says it cannot download it, create a secret token (scope DOWNLOADS:READ) in your
        // Mapbox account and put  MAPBOX_DOWNLOADS_TOKEN=sk.xxxx  in ~/.gradle/gradle.properties
        maven {
            url = uri("https://api.mapbox.com/downloads/v2/releases/maven")
            val secret = providers.gradleProperty("MAPBOX_DOWNLOADS_TOKEN").orNull
            if (secret != null) {
                credentials {
                    username = "mapbox"
                    password = secret
                }
                authentication { create<BasicAuthentication>("basic") }
            }
        }
    }
}
rootProject.name = "RouteNav"
include(":app")