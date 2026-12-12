#!/bin/sh
# builds launcher binaries with the web/ folder embedded
set -e
cd "$(dirname "$0")"
rm -rf launcher/web && cp -r web launcher/web
mkdir -p dist
cd launcher
CGO_ENABLED=0 GOOS=windows GOARCH=386 go build -trimpath -ldflags "-s -w -H windowsgui" -o "../dist/xmod Studio.exe" .
CGO_ENABLED=0 GOOS=linux GOARCH=amd64 go build -trimpath -ldflags "-s -w" -o ../dist/xmod-studio-linux .
rm -rf web
ls -la ../dist
