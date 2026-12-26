# TIC | Architecture and provenance

The [original desktop snapshot](graph/graph-snapshot.json) was recorded in
`6ea3898ed08f3175a8e5c3e7013f0920740a9e0d`. Its evidence, filenames and
requirements refer to `5b03ce9d3c563e71168e191f197f6e0e41e06bd4`.
The installed binary from that period had no confirmed build provenance.

Revision `fe28f82` moved the snapshot into this directory and grouped implementation,
headers and settings under [development/src/main](../development/src/main/).
Earlier test and tool references now correspond to
[development/src/test](../development/src/test/) and
[development/tools](../development/tools/). The historical snapshot is kept byte for byte.

## Current design

The [shared simulation](../development/src/main/include/tic/Workshop.h) takes station-local
coordinates and elapsed time from either input adapter. It owns the persistent work.
[Plugin.cpp](../development/src/main/Plugin.cpp) handles SKSE, control restoration and
serialization. [Scene.cpp](../development/src/main/Scene.cpp) owns transient world geometry.
[Feedback.cpp](../development/src/main/Feedback.cpp) exchanges ingredients for a vanilla
item only after confirmation.

See the [engineering guide](../development/docs/engineering.md) for the contracts and
[testing notes](../development/docs/testing/README.md) for evidence and limits of the alpha.
The historical graph predates both the VR adapter and brewing.
