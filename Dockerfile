FROM python:3.11-slim-bookworm

ENV DEBIAN_FRONTEND=noninteractive \
    PLATFORMIO_CORE_DIR=/root/.platformio

RUN apt-get update && apt-get install -y --no-install-recommends \
    git \
    curl \
    ca-certificates \
    usbutils \
    && rm -rf /var/lib/apt/lists/*

RUN pip install --no-cache-dir --upgrade pip \
    && pip install --no-cache-dir platformio esptool pyserial pillow

WORKDIR /workspace
