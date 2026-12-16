# miRack pre-renders SVGs to images, so plugins can't recolour SVG shapes at run time.
# Disable Bidoo's value-dependent knob tinting (knobs keep their default colour).
sed -i 's/this->sw->svg->handle->shapes/(NSVGshape*)NULL/g' src/BidooComponents.hpp
