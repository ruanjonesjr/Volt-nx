#!/data/data/com.termux/files/usr/bin/bash

# Uso:
#   source scripts/setup_android_env.sh [caminho_sdk] [caminho_ndk]
# Apenas configura variáveis de ambiente e gera local.properties (não compila).

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

SDK_CANDIDATES=(
  "${1:-}"
  "${ANDROID_SDK_ROOT:-}"
  "${ANDROID_HOME:-}"
  "$HOME/Android/Sdk"
  "$HOME/android-sdk"
  "/data/data/com.termux/files/usr/opt/android-sdk"
)

NDK_CANDIDATES=(
  "${2:-}"
  "${ANDROID_NDK_ROOT:-}"
  "${ANDROID_NDK_HOME:-}"
)

FOUND_SDK=""
for cand in "${SDK_CANDIDATES[@]}"; do
  if [ -n "$cand" ] && [ -d "$cand" ]; then
    FOUND_SDK="$cand"
    break
  fi
done

FOUND_NDK=""
for cand in "${NDK_CANDIDATES[@]}"; do
  if [ -n "$cand" ] && [ -d "$cand" ]; then
    FOUND_NDK="$cand"
    break
  fi
done

if [ -z "$FOUND_NDK" ] && [ -n "$FOUND_SDK" ] && [ -d "$FOUND_SDK/ndk" ]; then
  LATEST_NDK="$(find "$FOUND_SDK/ndk" -mindepth 1 -maxdepth 1 -type d 2>/dev/null | sort -V | tail -n 1)"
  if [ -n "$LATEST_NDK" ]; then
    FOUND_NDK="$LATEST_NDK"
  fi
fi

if [ -n "$FOUND_SDK" ]; then
  export ANDROID_HOME="$FOUND_SDK"
  export ANDROID_SDK_ROOT="$FOUND_SDK"
  if [ -d "$FOUND_SDK/platform-tools" ]; then
    case ":$PATH:" in
      *":$FOUND_SDK/platform-tools:"*) ;;
      *) export PATH="$FOUND_SDK/platform-tools:$PATH" ;;
    esac
  fi
  echo "[OK] SDK encontrado: $FOUND_SDK"
else
  echo "[AVISO] SDK nao encontrado automaticamente. Passe: source scripts/setup_android_env.sh /caminho/sdk /caminho/ndk"
fi

if [ -n "$FOUND_NDK" ]; then
  export ANDROID_NDK_ROOT="$FOUND_NDK"
  export ANDROID_NDK_HOME="$FOUND_NDK"
  echo "[OK] NDK encontrado: $FOUND_NDK"
else
  echo "[AVISO] NDK nao encontrado automaticamente."
fi

LOCAL_PROPS="$PROJECT_ROOT/local.properties"
{
  echo "# Gerado por scripts/setup_android_env.sh (sem compilar)"
  if [ -n "$FOUND_SDK" ]; then
    ESCAPED_SDK="${FOUND_SDK//\/\\}"
    echo "sdk.dir=${ESCAPED_SDK}"
  fi
  if [ -n "$FOUND_NDK" ]; then
    ESCAPED_NDK="${FOUND_NDK//\/\\}"
    echo "ndk.dir=${ESCAPED_NDK}"
  fi
} > "$LOCAL_PROPS"

echo "[OK] Atualizado: $LOCAL_PROPS"
