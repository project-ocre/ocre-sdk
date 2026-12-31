# What the images of all the samples and tests have in common, for ocre_image(). In your own project, write the name and the
# options directly.
#
# OCRE_IMAGE_TAG is the tag of the images, and also their version. OCRE_IMAGE_REVISION is only set for the images that are
# published: on another computer, the files can be different from the ones of the commit.

set(OCRE_IMAGE_TAG latest CACHE STRING "Tag of the images, such as 1.0")
set(OCRE_IMAGE_REVISION "" CACHE STRING "Commit that the images are made from")

# People start with the samples. The programs for tests are in another place, so that nobody takes them for examples.
set(OCRE_SAMPLES ghcr.io/project-ocre/samples)
set(OCRE_TESTING ghcr.io/project-ocre/testing)

set(OCRE_REPOSITORY https://github.com/project-ocre/ocre-sdk)

# A sample with a library that has another license sets this before
if(NOT DEFINED OCRE_IMAGE_LICENSE)
    set(OCRE_IMAGE_LICENSE Apache-2.0)
endif()

set(OCRE_IMAGE_OPTIONS
    --version ${OCRE_IMAGE_TAG}
    --license ${OCRE_IMAGE_LICENSE}
    --source ${OCRE_REPOSITORY}
    --describe-needs
)

# Everybody who gets a program with the GPL also has to get its text
if(EXISTS ${CMAKE_CURRENT_LIST_DIR}/LICENSES/${OCRE_IMAGE_LICENSE}.txt)
    list(APPEND OCRE_IMAGE_OPTIONS --file /LICENSE=${CMAKE_CURRENT_LIST_DIR}/LICENSES/${OCRE_IMAGE_LICENSE}.txt)
endif()

if(OCRE_IMAGE_REVISION)
    list(APPEND OCRE_IMAGE_OPTIONS --revision ${OCRE_IMAGE_REVISION})
endif()

# For each sample, but not for the project with all of them
if(NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_CURRENT_LIST_DIR)
    # Its page can also be in the directory above, for all the programs there
    set(page ${CMAKE_CURRENT_SOURCE_DIR})
    while(NOT EXISTS ${page}/README.md)
        cmake_path(GET page PARENT_PATH page)
    endwhile()
    cmake_path(RELATIVE_PATH page BASE_DIRECTORY ${CMAKE_CURRENT_LIST_DIR})

    # A link to the commit is always about this image, also when the page changes later
    if(OCRE_IMAGE_REVISION)
        set(commit ${OCRE_IMAGE_REVISION})
    else()
        set(commit main)
    endif()

    list(APPEND OCRE_IMAGE_OPTIONS
        --title ${PROJECT_NAME}
        --documentation ${OCRE_REPOSITORY}/blob/${commit}/${page}/README.md
    )
endif()
