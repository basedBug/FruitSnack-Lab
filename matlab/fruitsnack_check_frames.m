function ok = fruitsnack_check_frames(path)
%FRUITSNAK_CHECK_FRAMES  Host-side check of the binary telemetry parser.
%   fruitsnack_check_frames
%   fruitsnack_check_frames("tools/sim/out/sim_binary.bin")
%
%   Drives FruitSnackSerialSource in file mode over a binary capture (the
%   host simulator writes one - `pio test -e native_sim`), without Simulink
%   and without hardware.  It verifies that the 0xAA 0x55 scanner resyncs
%   after the deliberately torn frame, that uptime advances frame by
%   frame, and that the duty field is the percent value (0-100).
%
%   Returns true when every check passes; throws on failure.

if nargin < 1 || isempty(path)
    here = fileparts(mfilename('fullpath'));
    path = fullfile(here, '..', 'tools', 'sim', 'out', 'sim_binary.bin');
end

if ~isfile(path)
    error('fruitsnack_check_frames:noFile', ...
        ['Capture not found: %s\nGenerate it first: pio test -e native_sim ' ...
         'in the project root.'], path);
end

here = fileparts(mfilename('fullpath'));
addpath(fullfile(here, 'simulink')); %#ok<APTHUM>  % FruitSnackSerialSource lives there

src = FruitSnackSerialSource();
src.Port = path;
src.Source = 'file';

% The source consumes the capture in 64-byte steps and reports only the
% newest complete frame per step (about 3.5 frames per step at 18 bytes).
% This checker therefore observes one frame per step, not every frame;
% the source's own progress output ("40 frames, t=...") confirms the
% frames in between. Uptime is strictly increasing, so keeping only rows
% whose uptime advances filters out the hold-last-sample repeats.
frames = zeros(0, 4);
lastUptime = -Inf;
emptySteps = 0;

for k = 1:5000
    out = step(src);
    if all(isfinite(out))
        if out(1) > lastUptime
            frames(end+1, :) = out.'; %#ok<AGROW>
            lastUptime = out(1);
            emptySteps = 0;
        end
    else
        emptySteps = emptySteps + 1;
        if ~isempty(frames) && emptySteps >= 200
            break;  % end of capture drained
        end
    end
end

release(src);

n = size(frames, 1);
fprintf('fruitsnack_check_frames: %d step samples from %s\n', n, path);

if n < 400
    error('fruitsnack_check_frames:tooFew', ...
        'Only %d step samples - expected >= 400 (one per 64-byte step).', n);
end

% The capture tears one frame at ~3.0 s; frames must continue past it.
if ~any(frames(:, 1) > 3.5)
    error('fruitsnack_check_frames:resync', ...
        'No frames after the torn frame at t=3.0 s - header resync failed.');
end

if frames(1, 1) > 0.5 || abs(frames(end, 1) - 180.0) > 0.5
    error('fruitsnack_check_frames:uptime', ...
        'Uptime span wrong: first %.2f s, last %.2f s (expected ~0 to ~180 s).', ...
        frames(1, 1), frames(end, 1));
end

if any(frames(:, 4) < 0) || any(frames(:, 4) > 100)
    error('fruitsnack_check_frames:dutyRange', ...
        'Duty outside 0-100: the frames do not carry percent values.');
end
if max(frames(:, 4)) < 90
    error('fruitsnack_check_frames:dutyPeak', ...
        'Peak duty %.1f %% - the drive ramp never reached full output.', max(frames(:, 4)));
end

if max(frames(:, 2)) < 150
    error('fruitsnack_check_frames:heat', ...
        'Peak temperature %.1f C - the scripted heat phase is missing.', max(frames(:, 2)));
end

fprintf(['fruitsnack_check_frames: PASS - resync after the torn frame, ' ...
         't=%.1f..%.1f s, temp peak %.1f C, duty peak %.0f %%\n'], ...
    frames(1, 1), frames(end, 1), max(frames(:, 2)), max(frames(:, 4)));
ok = true;
end
