# Pictures of 3D models

The processor's version of two scenes shows pictures of things that were modelled in 3D: Rust's rover and stones
(described in `modules/suite_core/gui/GpuMars.h`, where the graphics card's version draws them live), the giants on its
horizon (`giants.h` here; pictures in both versions) and the Oscilloscope's knobs, switches and sockets (`scope.h` here).  All of them are our own models, made for this program.

`bake.cpp` takes the pictures with OpenGL (a software one will do) and writes `resources/art/mars.webp` and
`resources/art/scope.webp`; `MarsPictures.h` and `ScopePictures.h` in `modules/suite_core/gui` say where each lies.
It is built by hand, with the include paths and object files of the tests (`build/tests/CMakeFiles/VisualhzrTests.dir`):

    bake rover resources/art/mars.webp
    bake keepers resources/art/keepers.webp
    bake scope resources/art/scope.webp
    bake look:rover picture.png         (also look:head:<turn>, look:stone:<n>, look:giants, look:shoulders, look:keepers, look:drone)
