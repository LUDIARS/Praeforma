// @spec PF-UNITY-EDITOR
using System;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using UnityEditor;
using UnityEngine;

namespace Ludiars.Praeforma.Editor.Views
{
    internal sealed class SceneRequirementsView
    {
        private const int PageSize = 50;
        private readonly PraeformaWindow window;
        private SceneRequirementsContext context;
        private SceneRequirementsPage page;
        private EditorSpec[] catalog;
        private string error;
        private int fragmentOffset, catalogOffset, selected;
        private bool busy;
        private Vector2 scroll;

        internal SceneRequirementsView(PraeformaWindow window) { this.window = window; }

        internal async Task Refresh()
        {
            var target = SceneRequirementsContext.Capture();
            if (!target.Matches(context))
            {
                context = target;
                page = null;
                catalog = null;
                fragmentOffset = catalogOffset = selected = 0;
                busy = false;
                error = null;
            }
            if (busy || string.IsNullOrEmpty(target.ProjectId) || string.IsNullOrEmpty(target.SceneGuid)) return;
            await Load(context, null);
        }

        private bool IsCurrent(SceneRequirementsContext target)
            => window && ReferenceEquals(target, context) && target.Matches(SceneRequirementsContext.Capture());

        private async Task Load(SceneRequirementsContext target, Func<SceneRequirementsApi, CancellationToken, Task<SceneBindingResult>> mutation)
        {
            var cancel = window.Lifetime;
            busy = true;
            error = null;
            try
            {
                var api = new SceneRequirementsApi(target.Endpoint(), target.ProjectId, target.SceneGuid);
                if (mutation != null && !(await mutation(api, cancel)).ok)
                    throw new InvalidOperationException("Pf did not confirm the scene binding.");
                if (!IsCurrent(target)) return;
                var response = await api.Read(fragmentOffset, cancel);
                if (!IsCurrent(target)) return;
                if (!target.Accepts(response)) throw new InvalidOperationException("Pf returned a different project or scene.");
                page = response;
                if (!response.canEdit) { catalog = null; return; }
                var specPage = await new EditorWorkspaceApi().Specifications(target.ProjectId, catalogOffset, cancel);
                if (!IsCurrent(target)) return;
                if (specPage.items == null || Array.Exists(specPage.items, item => item == null || item.projectId != target.ProjectId))
                    throw new InvalidOperationException("Pf returned an invalid project page.");
                catalog = specPage.items;
                selected = 0;
            }
            catch (OperationCanceledException) when (!IsCurrent(target) || cancel.IsCancellationRequested)
            { /* A closed window or different scene owns no result. */ }
            catch (Exception e) { if (IsCurrent(target)) error = e.Message; }
            finally { if (ReferenceEquals(context, target)) busy = false; }
        }

        private void Bind(string id)
        {
            var target = context;
            _ = window.SafeRun(() => Load(target, (api, cancel) => api.Bind(id, target.ScenePath, cancel)));
        }

        private void Unbind(string id)
        {
            var target = context;
            _ = window.SafeRun(() => Load(target, (api, cancel) => api.Unbind(id, cancel)));
        }

        internal void OnGUI()
        {
            var current = SceneRequirementsContext.Capture();
            if (!current.Matches(context)) _ = window.SafeRun(Refresh);
            if (string.IsNullOrEmpty(current.ProjectId))
            { EditorGUILayout.HelpBox("Choose a Pf project in Projects.", MessageType.Info); return; }
            if (string.IsNullOrEmpty(current.SceneGuid))
            { EditorGUILayout.HelpBox("Save the active scene to display or link its requirements.", MessageType.Info); return; }

            EditorGUILayout.LabelField(current.ScenePath, EditorStyles.boldLabel);
            using (new EditorGUI.DisabledScope(busy))
            {
                if (GUILayout.Button("Reload")) _ = window.SafeRun(Refresh);
                if (error != null) EditorGUILayout.HelpBox(error, MessageType.Error);
                if (page == null) return;
                if (page.canEdit) DrawCatalog();
                using (var area = new EditorGUILayout.ScrollViewScope(scroll))
                {
                    scroll = area.scrollPosition;
                    EditorGUILayout.LabelField("Linked specifications", EditorStyles.boldLabel);
                    if (page.specs.Length == 0) EditorGUILayout.LabelField("No linked specifications.");
                    foreach (var spec in page.specs) DrawSpecification(spec);
                    EditorGUILayout.LabelField("Pending fragments in this Pf project", EditorStyles.boldLabel);
                    DrawPager(fragmentOffset, page.hasMore, offset => fragmentOffset = offset);
                    if (page.fragments.Length == 0) EditorGUILayout.LabelField("No pending fragments on this page.");
                    foreach (var fragment in page.fragments)
                    {
                        EditorGUILayout.LabelField(fragment.implementationState, EditorStyles.miniLabel);
                        EditorGUILayout.LabelField(fragment.content, EditorStyles.wordWrappedLabel);
                    }
                }
            }
        }

        private void DrawCatalog()
        {
            if (catalog == null) return;
            EditorGUILayout.LabelField("Link a project specification", EditorStyles.boldLabel);
            DrawPager(catalogOffset, catalog.Length == PageSize, offset => catalogOffset = offset);
            var choices = catalog.Where(item => !Array.Exists(page.specs, spec => spec.id == item.id)).ToArray();
            if (choices.Length == 0) return;
            selected = EditorGUILayout.Popup(Math.Min(selected, choices.Length - 1),
                choices.Select(item => item.code + "  " + item.title).ToArray());
            if (GUILayout.Button("Link to scene")) Bind(choices[selected].id);
        }

        private void DrawSpecification(SceneRequirement spec)
        {
            using (new EditorGUILayout.VerticalScope(EditorStyles.helpBox))
            {
                EditorGUILayout.LabelField(spec.code + "  " + spec.title, EditorStyles.wordWrappedLabel);
                EditorGUILayout.LabelField(spec.status + " · " + spec.projectVersion + " · v" + spec.version);
                EditorGUILayout.LabelField(spec.description ?? "", EditorStyles.wordWrappedLabel);
                DrawTerms("Acceptance criteria", spec.acceptance);
                DrawTerms("Measurements", spec.measurements);
                DrawTerms("Contracts", spec.contracts);
                DrawTerms("Implementation state", spec.implementation);
                if (page.canEdit && GUILayout.Button("Unlink from scene")) Unbind(spec.id);
            }
        }

        private static void DrawTerms(string label, string[] values)
        {
            EditorGUILayout.LabelField(label, EditorStyles.boldLabel);
            if (values == null || values.Length == 0) EditorGUILayout.LabelField("None recorded.");
            else foreach (var value in values) EditorGUILayout.LabelField(value, EditorStyles.wordWrappedLabel);
        }

        private void DrawPager(int offset, bool hasMore, Action<int> setOffset)
        {
            using (new EditorGUILayout.HorizontalScope())
            {
                using (new EditorGUI.DisabledScope(offset == 0))
                    if (GUILayout.Button("Previous")) { setOffset(offset - PageSize); _ = window.SafeRun(Refresh); }
                using (new EditorGUI.DisabledScope(!hasMore))
                    if (GUILayout.Button("Next")) { setOffset(offset + PageSize); _ = window.SafeRun(Refresh); }
            }
        }
    }
}
