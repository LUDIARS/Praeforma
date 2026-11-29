// @spec PF-UNITY-EDITOR
using System;

namespace Ludiars.Praeforma.Editor
{
    [Serializable] internal sealed class SceneRequirementsPage
    {
        public string projectId, sceneGuid;
        public SceneRequirement[] specs;
        public ScenePendingFragment[] fragments;
        public bool hasMore, canEdit;
    }

    [Serializable] internal sealed class SceneRequirement
    {
        public string id, code, title, description, projectVersion, status;
        public int version;
        public string[] acceptance, measurements, contracts, implementation;
    }

    [Serializable] internal sealed class ScenePendingFragment
    {
        public string id, content, implementationState;
    }

    [Serializable] internal sealed class SceneBindingInput { public string scenePath; }
    [Serializable] internal sealed class SceneBindingResult { public bool ok; }
}
