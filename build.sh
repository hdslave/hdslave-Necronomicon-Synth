#!/bin/sh
# Builds and tests Necronomicon in a Linux arm64 container: the image Melodee builds in (Debian bookworm, g++ 12,
# glibc 2.36, older than the MPC's 2.39). Pass make targets to run others, for example `./build.sh bench`.
set -eu
job_hook="${SP16_JOB_HOOK:-${HOME:-}/Library/Application Support/hdslave-development/test-job.sh}"
if [ -r "$job_hook" ]; then
    . "$job_hook"
    sp16_test_job "$(cd "$(dirname "$0")" && pwd -P)" --colima shared --docker-context "${DOCKER_CONTEXT:-colima-melodee}" -- "$(cd "$(dirname "$0")" && pwd -P)/${0##*/}" "$@"
fi
cd "$(dirname "$0")"
CONTEXT=${DOCKER_CONTEXT:-colima-melodee}
IMAGE=${NECRONOMICON_IMAGE:-melodee-builder}
exec docker --context "$CONTEXT" run --rm --platform linux/arm64 -v "$PWD:/work" -w /work "$IMAGE" \
    sh -c "make -j${SP16_JOB_BUILD_JOBS:-4} ${*:-all test}"
