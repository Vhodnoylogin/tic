# Third-party notices for TIC 0.3

The Windows build uses CommonLibSSE NG 9.1.0 for SKSE and the Skyrim runtime interfaces.
Its [COPYING](CommonLibSSE-NG-COPYING.txt) and
[exception text](CommonLibSSE-NG-EXCEPTIONS.md) accompany
the build. These files describe the upstream code.

Additional build dependencies are covered by their upstream notices.

* [OpenVR headers](OpenVR-LICENSE.txt)
* [spdlog](spdlog-LICENSE.txt)
* [fmt](fmt-LICENSE.txt)
* [rapidcsv](rapidcsv-LICENSE.txt)
* [DirectXMath](directxmath-LICENSE.txt)
* [DirectXTK](directxtk-LICENSE.txt)

The game installation supplies Skyrim, SKSE, Address Library and the OpenVR runtime.
TIC references item and sound descriptors in Skyrim.esm by form ID. The workshop
assets are generated from TIC geometry and material definitions. PyNifly is used
during asset generation. The ZIP contains no copy of PyNifly or game resources.

In VR, TIC can use the public VRIK plugin API revision 1 for temporary finger
ranges. The mod distribution does not include VRIK, HIGGS or BodySlots.

The root MIT license applies to original TIC code and assets. Each listed
dependency retains its own copyright, license and any applicable exception.
