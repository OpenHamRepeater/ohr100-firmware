# sdkconfig

If you change `sdkconfig.defaults`, you need to delete `sdkconfig` to let it be recreated from the `sdkconfig.defaults`

# Backwards Compatibility

This firmware is not in use anywhere yet. This means you do not need to try to implement any backwards compatibility. This includes accepting older binary data formats or converting already stored NVS/config_store data. This also means documentation does not need to say how something WAS done, only include details on how functionality currently exists or any future planned features.
