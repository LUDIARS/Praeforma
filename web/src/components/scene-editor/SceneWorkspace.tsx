import React from 'react';
import { useMutation } from '@tanstack/react-query';
import type { SceneDocument, SceneSource } from '../../../../shared/scene-editor.ts';
import { layersForFrame, type SceneLayer } from '../../../../shared/scene-layers.ts';
import { DesignCanvas, type CanvasSelection } from '../ux-design/DesignCanvas.tsx';
import { useCanvasHistory } from '../ux-design/useCanvasHistory.ts';
import { sceneApi } from '../../lib/scene-editor-api.ts';
import { SceneImport } from './SceneImport.tsx';
import { WebSceneEditor } from './WebSceneEditor.tsx';
import { emptyWebScene, useWebSceneHistory } from './useWebSceneHistory.ts';
import { useMobileUiEditing } from './useMobileUiEditing.ts';
import { SceneFrameLayers } from './SceneFrameLayers.tsx';
import { SceneLayerPanel } from './SceneLayerPanel.tsx';
import { useSceneLayerSources } from './useSceneLayerSources.ts';
import { SceneRolePanel } from './SceneRolePanel.tsx';
import { GameCapture } from './GameCapture.tsx';
import { SceneSuggestions } from './SceneSuggestions.tsx';
import { RegionAdjustment } from './RegionAdjustment.tsx';

/** server 側 bodyLimit (8MiB) と sources 上限 (20件) に余裕を見た取り込み上限。 */
const MAX_REFERENCE_BYTES=6*1024*1024;
const MAX_SOURCES=20;

export function SceneWorkspace({pid,lid,name,initial,canEdit}:{pid:string;lid:string;name:string;initial:SceneDocument;canEdit:boolean}):React.ReactElement {
  const history=useCanvasHistory(initial.canvas);const [sources,setSources]=React.useState<SceneSource[]>(initial.sources);
  const web=useWebSceneHistory(initial.web);const uiEditing=useMobileUiEditing();
  // 重ねるシーンの構成は保存対象。 表示・非表示は見る人の切替なので保存・undo に含めない (PF-SCENE-8)。
  const [layers,setLayers]=React.useState<SceneLayer[]>(initial.layers??[]);const [hiddenScenes,setHiddenScenes]=React.useState<ReadonlySet<string>>(new Set());
  const layerSources=useSceneLayerSources(pid,layers);
  // 描画物 (キャンバス) と役割 (SceneRolePanel) は別 UI。 選択だけを共有して同じ要素を指す (PF-SCENE-9)。
  const [selection,setSelection]=React.useState<CanvasSelection|null>(null);
  const [saved,setSaved]=React.useState(JSON.stringify({canvas:initial.canvas,sources:initial.sources,web:initial.web??emptyWebScene,layers:initial.layers??[]}));const [showImport,setShowImport]=React.useState(false);
  const [showReferences,setShowReferences]=React.useState(true);const [importError,setImportError]=React.useState('');
  const dirty=JSON.stringify({canvas:history.canvas,sources,web:web.value,layers})!==saved;
  React.useEffect(()=>{
    if(!dirty)return;
    const prevent=(event:BeforeUnloadEvent)=>event.preventDefault();
    const navigate=(event:MouseEvent)=>{
      if(event.button!==0||event.ctrlKey||event.metaKey||event.shiftKey||event.altKey)return;
      const link=event.target instanceof Element?event.target.closest('a[href]'):null;
      if(link instanceof HTMLAnchorElement&&link.target!=='_blank'&&!link.hasAttribute('download')&&link.href!==window.location.href&&!window.confirm('未保存の編集があります。保存せずに画面を移動しますか？')){event.preventDefault();event.stopPropagation();}
    };
    window.addEventListener('beforeunload',prevent);document.addEventListener('click',navigate,true);
    return()=>{window.removeEventListener('beforeunload',prevent);document.removeEventListener('click',navigate,true);};
  },[dirty]);
  const hasFrame=(frameId:string)=>history.canvas.frames.some(frame=>frame.id===frameId);
  const save=useMutation({mutationFn:()=>sceneApi.save(pid,lid,{canvas:history.canvas,sources:sources.filter(source=>hasFrame(source.frameId)),web:{...web.value,variants:web.value.variants.filter(variant=>hasFrame(variant.frameId))},layers:layers.filter(layer=>hasFrame(layer.frameId))}),
    onSuccess:({document})=>{history.reset(document.canvas);setSources(document.sources);web.reset(document.web??emptyWebScene);setLayers(document.layers??[]);setSaved(JSON.stringify({canvas:document.canvas,sources:document.sources,web:document.web??emptyWebScene,layers:document.layers??[]}));}});
  const [adjusting,setAdjusting] = React.useState(false);
  const [imageId,setImageId] = React.useState('');
  const images = sources.filter(s => s.image && hasFrame(s.frameId));
  const current = images.find(s => s.id === imageId) ?? images[0];
  const addImage = (image:string,width:number,height:number,label:string):boolean => {
    if (!canEdit || save.isPending) return false;
    const liveSources = sources.filter(s=>hasFrame(s.frameId));
    if (image.length > 3_000_000 || liveSources.length >= MAX_SOURCES || history.canvas.frames.length >= 200 ||
        width > 100000 || height > 100000 || liveSources.reduce((sum,s)=>sum+(s.image?.length??0),image.length)>MAX_REFERENCE_BYTES) {
      setImportError('画像または画面数が保存上限を超えます。画像を縮小するか、不要な画面を整理してください。'); return false;
    }
    const id = crypto.randomUUID();
    const source = {id:crypto.randomUUID(),frameId:id,image,runtime:null,fingerprint:null,notes:[]};
    const x = Math.min(100000, Math.max(0,...history.canvas.frames.map(f=>f.x+f.width))+80);
    history.replace({...history.canvas,frames:[...history.canvas.frames,{id,name:label.slice(0,200),description:'',
      states:[],x,y:70,width,height,viewport:{width,height}}]});
    setSources(previous=>[...previous,source]); setSelection({kind:'frame',id}); setImageId(source.id);
    setImportError(''); return true;
  };
  return <div className="scene-workspace">
    <div className="scene-heading"><span>{dirty?'未保存の変更があります':history.canvas.revision===0?'既存の配置を表示しています。保存するとシーン設計として記録します。':'保存済みの画面を表示しています'}</span><label><input type="checkbox" checked={showReferences} onChange={e=>setShowReferences(e.target.checked)}/>元画像を重ねる</label><button type="button" className="ghost" disabled={!canEdit||save.isPending} onClick={()=>setShowImport(!showImport)}>キャプチャ・ノードを取り込む</button><button type="button" className="ghost web-ui-edit-open" onClick={uiEditing.open}>UIを全画面で編集</button></div>
    {save.error?<p role="alert" className="err-text">保存できませんでした。権限・入力内容を確認してください。他の変更と競合した場合は、編集内容を控えてから開き直してください。</p>:null}
    {importError?<p role="alert" className="err-text">{importError}</p>:null}
    {canEdit && <GameCapture pid={pid} disabled={save.isPending} onApply={addImage}/>}
    <SceneSuggestions pid={pid} lid={lid} canvas={history.canvas} onChange={history.replace} disabled={!canEdit || save.isPending}/>
    {images.length > 0 && <section className="panel"><button aria-expanded={adjusting} onClick={()=>setAdjusting(!adjusting)}>シーン調整画像調整</button>
      {adjusting && current && <><label>対象画像 <select value={current.id} onChange={e=>setImageId(e.target.value)}>
        {images.map(s=><option key={s.id} value={s.id}>{history.canvas.frames.find(f=>f.id===s.frameId)?.name}</option>)}</select></label>
        <RegionAdjustment key={current.id} pid={pid} lid={lid} source={current} revision={history.canvas.revision}
          name={history.canvas.frames.find(f=>f.id===current.frameId)!.name} disabled={!canEdit || save.isPending}
          saved={!dirty && history.canvas.revision>0} onApply={(img,w,h)=>addImage(img,w,h,(history.canvas.frames.find(f=>f.id===current.frameId)?.name??'画面')+'（調整案）')}/></>}
    </section>}
    {showImport?<SceneImport pid={pid} lid={lid} disabled={!canEdit||save.isPending} onApply={(canvas,source)=>{
      // 保存要求は 8MiB 上限。 取り込み時点で超過を知らせ、 保存時に編集ごと失うのを避ける。
      const total=[...sources,source].reduce((sum,item)=>sum+(item.image?.length??0),0);
      if(total>MAX_REFERENCE_BYTES||sources.length>=MAX_SOURCES) {
        setImportError('取り込み済みの資料が多すぎます。不要な画面を削除してから取り込み直してください。');return;
      }
      setImportError('');
      const offset=Math.max(0,...history.canvas.frames.map(frame=>frame.x+frame.width))+80;
      history.replace({...history.canvas,frames:[...history.canvas.frames,...canvas.frames.map(frame=>({...frame,x:offset,y:70}))],elements:[...history.canvas.elements,...canvas.elements]});
      setSources(current=>[...current,source]);
    }}/>:null}
    <DesignCanvas showLayers separateRoles selection={selection} onSelectionChange={setSelection} referenceImages={showReferences?Object.fromEntries(sources.filter(source=>source.image).map(source=>[source.frameId,source.image!])):undefined} canvas={history.canvas} onChange={history.replace} onPreview={history.preview} onCancelPreview={history.cancelPreview} onUndo={history.undo} onRedo={history.redo} canUndo={history.canUndo} canRedo={history.canRedo} onSave={()=>save.mutate()} isSaving={save.isPending} isReadOnly={!canEdit||save.isPending}
      hideElements={hiddenScenes.has(lid)} renderFrameOverlay={frame=><SceneFrameLayers base={frame} layers={layersForFrame(layers,frame.id)} sources={layerSources} hidden={hiddenScenes}/>} />
    <SceneRolePanel canvas={history.canvas} selection={selection} onSelect={setSelection} onChange={history.replace} disabled={!canEdit||save.isPending} />
    {/* 主表示は画面と構成要素 (キャンバス)。 重ね合わせ・取り込み資料・WebUI DOM/CSS は必要な時だけ開く。 全画面のUI編集中は中身を出すため開いておく。 */}
    <details className="panel scene-extras" open={uiEditing.isEditing || undefined}><summary>重ね合わせ・取り込み資料・WebUI DOM/CSS</summary>
    <SceneLayerPanel pid={pid} lid={lid} sceneName={name} canvas={history.canvas} layers={layers} sources={layerSources} hidden={hiddenScenes} disabled={!canEdit||save.isPending} onLayersChange={setLayers} onHiddenChange={setHiddenScenes} />
    <details><summary>取り込んだ資料と対応するノード</summary>{sources.filter(source=>hasFrame(source.frameId)).map(source=><article key={source.id}>
      <h3>{history.canvas.frames.find(frame=>frame.id===source.frameId)?.name}</h3>
      {source.image?<img className="scene-reference" src={source.image} alt="採用したキャプチャ"/>:null}<p className="meta">{source.fingerprint}</p>
      {source.runtime?<><p>{source.runtime.source} / {source.runtime.capturedAt}</p><ul>{source.runtime.nodes.map(node=><li key={node.id}>{node.label} — {node.id}{node.parentId?` / 親: ${node.parentId}`:''}{node.ontologyRef?` / 定義: ${node.ontologyRef}`:''}</li>)}</ul></>:null}
      <ul>{source.notes.map((note,index)=><li key={index}>{note}</li>)}</ul>
    </article>)}</details>
    <WebSceneEditor canvas={history.canvas} value={web.value} onChange={web.change} disabled={!canEdit||save.isPending} onUndo={web.undo} onRedo={web.redo} canUndo={web.canUndo} canRedo={web.canRedo}
      isEditing={uiEditing.isEditing} onOpenEditing={uiEditing.open} onCloseEditing={uiEditing.close} save={{onSave:()=>save.mutate(),canSave:canEdit,isSaving:save.isPending,isDirty:dirty,hasFailed:!!save.error}} />
    </details>
  </div>;
}
