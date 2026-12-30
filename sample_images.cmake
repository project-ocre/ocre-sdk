# What the images of all the samples and tests have in common, for ocre_image(). In your own project, write the name and the
# options directly.
#
# OCRE_IMAGE_TAG is the tag of the images, and also their version.

set(OCRE_IMAGE_TAG latest CACHE STRING "Tag of the images, such as 1.0")

# People start with the samples. The programs for tests are in another place, so that nobody takes them for examples.
set(OCRE_SAMPLES ghcr.io/project-ocre/samples)
set(OCRE_TESTING ghcr.io/project-ocre/testing)

set(OCRE_IMAGE_OPTIONS
    --version ${OCRE_IMAGE_TAG}
    --license Apache-2.0
    --source https://github.com/project-ocre/ocre-sdk
)
