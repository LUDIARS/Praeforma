// @spec PF-UNITY-EDITOR
using UnityEditor;
using UnityEngine.SceneManagement;

namespace Ludiars.Praeforma.Editor.Views
{
    internal sealed class SceneRequirementsContext
    {
        internal readonly string ProjectId, SceneGuid, ScenePath;
        private readonly string url, token;
        private readonly bool local;

        internal SceneRequirementsContext(string projectId, string guid, string path, string url, string token, bool local)
        {
            ProjectId = projectId;
            SceneGuid = guid;
            ScenePath = path;
            this.url = url;
            this.token = token;
            this.local = local;
        }

        internal static SceneRequirementsContext Capture()
        {
            var path = SceneManager.GetActiveScene().path;
            var guid = string.IsNullOrEmpty(path) ? "" : AssetDatabase.AssetPathToGUID(path);
            return new SceneRequirementsContext(AuthStorage.LastProjectId, guid, path,
                AuthStorage.BaseUrl, AuthStorage.Token, AuthStorage.LocalMode);
        }

        internal bool Matches(SceneRequirementsContext other)
            => other != null && ProjectId == other.ProjectId && SceneGuid == other.SceneGuid && ScenePath == other.ScenePath
                && url == other.url && token == other.token && local == other.local;

        internal bool Accepts(SceneRequirementsPage response)
            => response != null && response.projectId == ProjectId && response.sceneGuid == SceneGuid
                && response.specs != null && response.fragments != null;

        internal EditorEndpoint Endpoint() => new EditorEndpoint(url, token, local);
    }
}
