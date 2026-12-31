// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import { useRef, useState, useSyncExternalStore, type ChangeEvent } from 'react';
import { Box, CircularProgress, IconButton, Slider, ToggleButton, Tooltip, Typography } from '@mui/material';
import LoopIcon from '@mui/icons-material/Loop';
import PauseIcon from '@mui/icons-material/Pause';
import PlayArrowIcon from '@mui/icons-material/PlayArrow';
import PowerSettingsNewIcon from '@mui/icons-material/PowerSettingsNew';
import UploadFileIcon from '@mui/icons-material/UploadFile';
import { webAudioEngine } from '../bridge/web/WebAudioEngine';
import { useJuceToggleValue } from '../hooks/useJuceParam';
import { showErrorDialog } from '../store/dialogStore';

// Web デモの再生バー。プラグインでは DAW が音を流すので、Web デモにだけある。

const formatTime = (seconds: number): string => {
  const whole = Math.floor(Math.max(0, seconds));
  return `${Math.floor(whole / 60)}:${String(whole % 60).padStart(2, '0')}`;
};
const timeText = { fontFamily: '"Red Hat Mono", monospace', fontSize: '0.7rem', minWidth: 38 };
const smallToggle = { width: 28, height: 28, p: 0, border: '1px solid', borderColor: 'divider' };

const showError = (message: string) => (error: unknown) => {
  void showErrorDialog(message, error instanceof Error ? error.message : String(error));
};

export function WebTransportBar() {
  const { isPlaying, position, duration, loop, loading, sourceName } = useSyncExternalStore(
    webAudioEngine.subscribeTransport,
    webAudioEngine.getTransport,
  );
  const { value: bypassed, setValue: setBypassed } = useJuceToggleValue('BYPASS');
  // シークのつまみをつかんでいる間の位置（離すまで音は動かさない）
  const [dragged, setDragged] = useState<number | null>(null);
  const fileInput = useRef<HTMLInputElement>(null);

  // play() と start() は、このクリックの間に音を出す許可を取る。手前に await を置かないこと
  const togglePlaying = () => {
    if (isPlaying) webAudioEngine.pause();
    else webAudioEngine.play().catch(showError('Could not start the audio.'));
  };
  const chooseFile = () => {
    webAudioEngine.start().catch(showError('Could not start the audio.'));
    fileInput.current?.click();
  };
  const loadChosenFile = (event: ChangeEvent<HTMLInputElement>) => {
    const file = event.target.files?.[0];
    event.target.value = ''; // 同じファイルをもう一度選べるように
    if (file) webAudioEngine.loadFile(file).catch(showError(`Could not open ${file.name}.`));
  };

  return (
    <Box
      sx={{
        display: 'flex',
        alignItems: 'center',
        gap: 1,
        px: 1.5,
        py: 0.5,
        borderRadius: 2,
        boxShadow: 8,
        backgroundColor: 'background.default',
      }}
    >
      <Tooltip title={loading ? 'Loading…' : isPlaying ? 'Pause' : 'Play'}>
        <span>
          <IconButton
            aria-label={isPlaying ? 'Pause' : 'Play'}
            onClick={togglePlaying}
            disabled={loading}
            size='small'
            sx={{ color: 'primary.main', border: '1.5px solid', width: 32, height: 32 }}
          >
            {loading ? <CircularProgress size={16} thickness={5} /> : isPlaying ? <PauseIcon fontSize='small' /> : <PlayArrowIcon fontSize='small' />}
          </IconButton>
        </span>
      </Tooltip>

      <Tooltip title='Loop'>
        <ToggleButton value='loop' aria-label='Loop' selected={loop} onChange={() => webAudioEngine.setLoop(!loop)} sx={smallToggle}>
          <LoopIcon fontSize='small' />
        </ToggleButton>
      </Tooltip>

      <Typography sx={{ ...timeText, textAlign: 'right' }}>{formatTime(dragged ?? position)}</Typography>
      <Slider
        aria-label='Position'
        size='small'
        min={0}
        max={duration || 1}
        step={0.01}
        disabled={duration === 0}
        value={Math.min(duration || 1, dragged ?? position)}
        onChange={(_, value) => setDragged(value as number)}
        onChangeCommitted={(_, value) => {
          webAudioEngine.seek(value as number);
          setDragged(null);
        }}
        sx={{ flex: 1, mx: 0.5 }}
      />
      <Typography sx={timeText}>{formatTime(duration)}</Typography>

      <Tooltip title='Bypass (A/B)'>
        <ToggleButton
          value='bypass'
          aria-label='Bypass'
          selected={bypassed}
          onChange={() => setBypassed(!bypassed)}
          sx={{
            ...smallToggle,
            color: 'text.secondary',
            '&.Mui-selected': { color: 'warning.main', borderColor: 'warning.main', backgroundColor: 'rgba(255, 167, 38, 0.15)' },
          }}
        >
          <PowerSettingsNewIcon fontSize='small' />
        </ToggleButton>
      </Tooltip>

      <Tooltip title={`Load audio file (current: ${sourceName})`}>
        <span>
          <IconButton aria-label='Load audio file' onClick={chooseFile} disabled={loading} size='small' sx={{ color: 'text.secondary' }}>
            <UploadFileIcon fontSize='small' />
          </IconButton>
        </span>
      </Tooltip>
      <input ref={fileInput} type='file' accept='audio/*,.wav,.mp3,.flac,.m4a,.aac,.ogg' hidden onChange={loadChosenFile} />
    </Box>
  );
}
