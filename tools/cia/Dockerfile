# The tools that pack the port into an installable .cia, on top of the
# image the port itself is built in (see tools/make-cia.sh):
#
#   makerom     packs the executable, icon and banner into a .cia
#               (https://github.com/3DSGuy/Project_CTR, MIT)
#   bannertool  makes a banner out of a picture and a sound
#               (https://github.com/carstene1ns/3ds-bannertool, MIT)
#   pycgfx      turns a glTF scene into a banner model (CGFX), for the
#               animated banner
#               (https://github.com/skyfloogle/pycgfx, MIT)
#   ffmpeg      plays the flagship's tune, a .mod file, into a .wav
#   Python 3.12 with Pillow and gltflib, for tools/cia/banner_art.py,
#               tools/cia/banner_model.py and pycgfx (which needs 3.12;
#               the base image has 3.11), copied from the official image
#               on the same Debian release
#
# The icon is made with smdhtool, which the base image has.
FROM devkitpro/devkitarm:latest

RUN apt-get update \
 && apt-get install -y --no-install-recommends ffmpeg \
 && rm -rf /var/lib/apt/lists/*

COPY --from=python:3.12-slim-bookworm@sha256:935c3c5b12357a7e10caa9c1e6ca5692344d97cf229832ef584be2cec9fc03df \
	/usr/local/ /usr/local/
RUN ldconfig \
 && python3.12 -m pip install --no-cache-dir --disable-pip-version-check \
	gltflib==1.0.13 pillow==11.2.1

# Pinned to the revisions this was written and tested against.
ARG MAKEROM_REV=d52c2b0e788c2d085763d7c5dcc4b2edd9ffb7d8
ARG BANNERTOOL_REV=734d33be79fd3f8c29c6296158f06ac7c5ca9dcb
ARG PYCGFX_REV=6c2e0cd53a5f4c3265b9aa9a1f30806f8291116e

RUN git clone https://github.com/skyfloogle/pycgfx.git /opt/pycgfx \
 && git -C /opt/pycgfx checkout -q "$PYCGFX_REV" \
 && rm -rf /opt/pycgfx/.git /opt/pycgfx/*.gif

RUN git clone https://github.com/3DSGuy/Project_CTR.git /tmp/ctr \
 && git -C /tmp/ctr checkout -q "$MAKEROM_REV" \
 && make -C /tmp/ctr/makerom deps \
 && make -C /tmp/ctr/makerom \
 && install -m 755 /tmp/ctr/makerom/bin/makerom /usr/local/bin/makerom \
 && rm -rf /tmp/ctr

RUN git clone https://github.com/carstene1ns/3ds-bannertool.git /tmp/bt \
 && git -C /tmp/bt checkout -q "$BANNERTOOL_REV" \
 && cmake -S /tmp/bt -B /tmp/bt/build -DCMAKE_BUILD_TYPE=Release \
 && cmake --build /tmp/bt/build \
 && install -m 755 /tmp/bt/build/bannertool /usr/local/bin/bannertool \
 && rm -rf /tmp/bt
