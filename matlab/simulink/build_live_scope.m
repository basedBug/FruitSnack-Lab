function build_live_scope(portName, varargin)
%BUILD_LIVE_SCOPE  Live Simulink scopes for the FruitSnack binary telemetry.
%
%   build_live_scope("COM7")
%   build_live_scope("COM7", "SampleTime", 0.1, "TimeSpan", 120)
%   build_live_scope("COM7", "Save", true)
%
%   Requires Simulink and Instrument Control Toolbox (for serialport).  This
%   does not use the instrumentblks library; the serial port is wrapped in
%   FruitSnackSerialSource.m and used through a standard MATLAB System block.
%
%   The model sends STX (0x02) when the simulation starts.  The firmware then
%   sends 18-byte frames:
%
%       uint8 0xAA, uint8 0x55,
%       single seconds, single temp_c, single setpoint_c, single duty
%
%   at 10 Hz.  By default the model steps at 5 Hz and emits the latest frame
%   each step, which keeps the scope window repainting smoothly; build with
%   "SampleTime", 0.1 to plot the full 10 Hz stream.  The receiver scans for
%   the AA 55 header, reads the 16-byte payload, and typecasts it to four
%   singles.  ETX (0x03) is sent when the simulation stops, restoring the
%   ASCII telemetry used by fruitsnack_log.
%
%   The scope window has two stacked displays: PV (process value) and SP
%   (setpoint) share the top plot, and CV (controller value) has the bottom
%   plot.
%
%   Simulation pacing is enabled so simulation time tracks wall time.  Without
%   it the non-blocking source lets Simulink run far faster than the 10 Hz
%   device, and the scopes appear empty even when frames are arriving.

if nargin < 1 || isempty(portName)
    error('build_live_scope:port', 'Pass the serial port name, for example "COM7".');
end
portName = char(portName);

p = inputParser;
p.addParameter('SampleTime', 0.2, @(x) isnumeric(x) && isscalar(x) && x > 0);
p.addParameter('TimeSpan', 120, @(x) isnumeric(x) && isscalar(x) && x > 0);
p.addParameter('Save', false, @(x) islogical(x) || isnumeric(x));
p.parse(varargin{:});
dt = p.Results.SampleTime;
timeSpan = p.Results.TimeSpan;

thisDir = fileparts(mfilename('fullpath'));
addpath(thisDir, '-begin');

clsFile = which('FruitSnackSerialSource');
if isempty(clsFile)
    error('build_live_scope:classMissing', ...
        'FruitSnackSerialSource.m is not on the MATLAB path. Run this from the folder containing both files.');
end
fprintf('Using class: %s\n', clsFile);
expected = fullfile(thisDir, 'FruitSnackSerialSource.m');
if ~strcmpi(clsFile, expected)
    warning('build_live_scope:classShadow', ...
        ['MATLAB is using %s, not %s. Close the model, fix the MATLAB path, ' ...
         'and run clear classes (or restart MATLAB) before regenerating.'], ...
        clsFile, expected);
end

% Fail early rather than opening a port that is not the device.  If the port
% list is unavailable, let serialport report the real error at setup.
listOk = false;
available = {};
try
    available = cellstr(serialportlist("available"));
    listOk = true;
catch
end
if listOk
    if isempty(available)
        warning('build_live_scope:noPorts', ...
            'serialportlist found no serial ports. %s may fail to open.', portName);
    else
        fprintf('Available serial ports: %s\n', strjoin(available, ', '));
        if ~any(strcmpi(available, portName))
            error('build_live_scope:portMissing', ...
                'Port %s is not available. Available ports: %s', ...
                portName, strjoin(available, ', '));
        end
    end
else
    warning('build_live_scope:portList', ...
        'Could not list serial ports. Continuing; serialport will report if %s cannot be opened.', ...
        portName);
end

mdl = 'fruitsnack_live_scope';
if bdIsLoaded(mdl)
    close_system(mdl, 0);
end
new_system(mdl);
open_system(mdl);

% The MATLAB System block hosts FruitSnackSerialSource.  Its public
% properties (Port, Baud, Timeout) appear as block parameters.
add_block('simulink/User-Defined Functions/MATLAB System', [mdl '/Source'], ...
    'Position', [30 90 190 190]);
set_param([mdl '/Source'], 'System', 'FruitSnackSerialSource');

% serialport is MATLAB-only; force interpreted execution before the model
% compiles, otherwise Simulink tries to generate C and rejects the block.
if ~setIf([mdl '/Source'], {'SimulateUsing'}, 'Interpreted execution')
    if ~setIf([mdl '/Source'], {'SimulateUsing'}, 'Interpreted Execution')
        error('build_live_scope:simMode', ...
            'Could not set SimulateUsing. Open the Source block and select "Interpreted execution".');
    end
end
try
    simMode = char(get_param([mdl '/Source'], 'SimulateUsing'));
    if ~contains(lower(simMode), 'interpreted')
        error('build_live_scope:simModeValue', ...
            'Source block is set to "%s", not interpreted execution.', simMode);
    end
catch err
    if strcmp(err.identifier, 'build_live_scope:simModeValue')
        rethrow(err);
    end
    warning('build_live_scope:simModeRead', ...
        'Could not read SimulateUsing back; verify it in the Source block dialog.');
end

if ~setIf([mdl '/Source'], {'Port'}, portName)
    error('build_live_scope:portParam', ...
        'Could not set Port to %s. Open the Source block and set it manually.', portName);
end
try
    actualPort = char(get_param([mdl '/Source'], 'Port'));
    fprintf('Source block port: %s\n', actualPort);
    if ~strcmpi(actualPort, portName)
        error('build_live_scope:portMismatch', ...
            'Source block Port is "%s", expected "%s".', actualPort, portName);
    end
catch err
    if strcmp(err.identifier, 'build_live_scope:portMismatch')
        rethrow(err);
    end
    warning('build_live_scope:portRead', ...
        'Could not read the Source port back; verify it in the block dialog.');
end

setIf([mdl '/Source'], {'Baud'}, '921600');
setIf([mdl '/Source'], {'Timeout'}, '2');
% The Source block has no SampleTime parameter (its dialog exposes only the
% class properties), so the step rate comes from the solver FixedStep set
% below; the block inherits it.

add_block('simulink/Signal Routing/Demux', [mdl '/Demux'], ...
    'Position', [250 110 270 190], 'Outputs', '4');

% One scope with two stacked displays: PV and SP reach the top display
% through a Bus Creator so the legend keeps the individual signal names,
% and CV gets the bottom display.  Two ports for two displays keeps the
% port-to-display mapping one-to-one; extra ports would pile onto the last
% display instead.
add_block('simulink/Signal Routing/Bus Creator', [mdl '/PV_SP'], ...
    'Position', [300 95 320 165], 'Inputs', '2');
add_block('simulink/Sinks/Scope', [mdl '/Scope'], ...
    'Position', [360 70 410 180]);
set_param([mdl '/Scope'], 'NumInputPorts', '2');
add_block('simulink/Sinks/To Workspace', [mdl '/Log'], ...
    'Position', [360 260 440 300], ...
    'VariableName', 'fs_log', 'SaveFormat', 'Timeseries', 'Decimation', '10');
add_block('simulink/Sinks/Display', [mdl '/Latest'], ...
    'Position', [360 340 440 380]);

add_line(mdl, 'Source/1', 'Demux/1', 'autorouting', 'on');
% The Scope legend uses the signal names, so name the three lines that feed
% the scope.  Without this the legend would show blank or generic entries.
hPV = add_line(mdl, 'Demux/2', 'PV_SP/1', 'autorouting', 'on');
set_param(hPV, 'Name', 'PV');
hSP = add_line(mdl, 'Demux/3', 'PV_SP/2', 'autorouting', 'on');
set_param(hSP, 'Name', 'SP');
hCV = add_line(mdl, 'Demux/4', 'Scope/2', 'autorouting', 'on');
set_param(hCV, 'Name', 'CV');
add_line(mdl, 'PV_SP/1', 'Scope/1', 'autorouting', 'on');
add_line(mdl, 'Source/1', 'Log/1', 'autorouting', 'on');
add_line(mdl, 'Source/1', 'Latest/1', 'autorouting', 'on');

% Scroll rather than sweep and open the scope automatically when the
% simulation starts.
try
    set_param([mdl '/Scope'], 'TimeSpan', num2str(timeSpan));
    set_param([mdl '/Scope'], 'TimeSpanOverrunAction', 'Scroll');
catch
end
setIf([mdl '/Scope'], {'OpenAtSimulationStart'}, 'on');

% Legends come from the signal names set above.  YLimits is applied before
% AxesScaling because setting manual limits after Auto flips the scope back
% to Manual.  The initial limits show the expected ranges before data
% arrives.  AxesScaling is a scope-level property (not per display), so both
% displays auto-fit once frames flow.
configureScope([mdl '/Scope'], {[0 300], [0 100]}, ...
    {'Temperature (C)', 'Duty (%)'}, {'PV & SP (C)', 'CV (%)'});

set_param(mdl, 'Solver', 'FixedStepDiscrete');
set_param(mdl, 'FixedStep', num2str(dt));
set_param(mdl, 'StopTime', 'inf');

% The MATLAB System block is interpreted, so the model must run in normal
% mode.  Pacing then pins simulation time to wall time.
try
    set_param(mdl, 'SimulationMode', 'normal');
catch err
    warning('build_live_scope:simulationMode', ...
        'Could not set SimulationMode to normal: %s', err.message);
end
try
    set_param(mdl, 'EnablePacing', 'on');
    set_param(mdl, 'PacingRate', '1');
    fprintf('Simulation pacing enabled at 1x real time.\n');
catch err
    warning('build_live_scope:pacing', ...
        ['Could not enable simulation pacing (%s). Run ' ...
         'set_param(''%s'',''EnablePacing'',''on'') in the MATLAB Command ' ...
         'Window before pressing Run.'], err.message, mdl);
end

if p.Results.Save
    save_system(mdl);
    fprintf('Saved %s.slx\n', mdl);
end

fprintf('Model %s is ready.\n', mdl);
fprintf('  Port: %s    Baud: 921600    Sample time: %.2f s\n', portName, dt);
fprintf('  Pacing: 1x real time. The scope advances with wall time.\n');
fprintf('  Press Run. The Source block retries STX until frames arrive.\n');
fprintf('  Stop, then run fruitsnack_log once (or send 0x03) to restore ASCII.\n');
end

function configureScope(blk, yLimits, yLabels, titles)
%CONFIGURESCOPE  Stack the displays and add legends and readable,
% auto-scaling axes.  YLIMITS, YLABELS and TITLES are cell arrays with one
% entry per display, ordered top to bottom.
cfg = get_param(blk, 'ScopeConfiguration');
cfg.LayoutDimensions = [numel(yLimits) 1];

for i = 1:numel(yLimits)
    cfg.ActiveDisplay = num2str(i);
    cfg.YLimits = yLimits{i};
    cfg.ShowLegend = true;
    cfg.YLabel = yLabels{i};
    cfg.Title = titles{i};
    cfg.TimeUnits = 'Seconds';

    % Set this last: assigning YLimits after AxesScaling forces Manual mode.
    % AxesScaling is scope-level, so the last display's write is the one
    % that sticks; every display writes the same value here.
    cfg.AxesScaling = 'Auto';

    if ~strcmpi(cfg.AxesScaling, 'Auto')
        warning('build_live_scope:scopeScaling', ...
            'Could not enable auto-scaling on %s display %d; use Scale Y-axis Limits manually.', ...
            blk, i);
    end
end
end

function ok = setIf(blk, names, value)
%SETIF  Try several mask/block parameter names, succeeding on the first one.
ok = false;
for i = 1:numel(names)
    try
        set_param(blk, names{i}, value);
        ok = true;
        return;
    catch
    end
end
end
