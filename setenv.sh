EMSDK_DIR="$HOME/Projects/skia/emsdk"
if [ -d "$EMSDK_DIR" ] ; then
  source "$EMSDK_DIR/emsdk_env.sh"
else
  echo "EMSDK directory not found: $EMSDK_DIR"
fi
