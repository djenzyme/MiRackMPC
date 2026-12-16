# Rack 0.6 renamed PulseGenerator::pulseTime to triggerDuration.
grep -rlZ pulseTime src | xargs -0 -r sed -i 's/\bpulseTime\b/triggerDuration/g'
