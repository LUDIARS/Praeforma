import React from 'react';
import { fetchRevisionImage } from '../../lib/revision-tasks-api.ts';

/** Object URL of an authenticated image; revoked when the url changes or the component unmounts. */
export function useRevisionImage(url: string | null): { src: string | null; failed: boolean } {
  const [state, setState] = React.useState<{ src: string | null; failed: boolean }>({ src: null, failed: false });
  React.useEffect(() => {
    if (!url) { setState({ src: null, failed: false }); return undefined; }
    const controller = new AbortController();
    let objectUrl: string | null = null;
    fetchRevisionImage(url, controller.signal).then((blob) => {
      objectUrl = URL.createObjectURL(blob);
      setState({ src: objectUrl, failed: false });
    }).catch(() => { if (!controller.signal.aborted) setState({ src: null, failed: true }); });
    return () => { controller.abort(); if (objectUrl) URL.revokeObjectURL(objectUrl); };
  }, [url]);
  return state;
}
