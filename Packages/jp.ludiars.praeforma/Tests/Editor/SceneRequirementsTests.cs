using Ludiars.Praeforma.Editor.Views;
using NUnit.Framework;

namespace Ludiars.Praeforma.Editor.Tests
{
    public class SceneRequirementsTests
    {
        private static SceneRequirementsContext Context(string scene, string path = "Assets/Level.unity")
            => new SceneRequirementsContext("project-a", scene, path, "http://localhost:8889", "", true);

        [Test]
        public void RequirementsBelongToTheCapturedProjectAndScene()
        {
            var target = Context("guid-a");
            var response = new SceneRequirementsPage
            {
                projectId = "project-a", sceneGuid = "guid-a",
                specs = new[] { new SceneRequirement {
                    acceptance = new[] { "Click" }, measurements = new[] { "Score" },
                    contracts = new[] { "Reward" }, implementation = new[] { "implemented" },
                } },
                fragments = new[] { new ScenePendingFragment { content = "Follow-up" } },
            };
            Assert.IsTrue(target.Accepts(response));
            Assert.IsFalse(Context("guid-b").Accepts(response));
            response.projectId = "project-b";
            Assert.IsFalse(target.Accepts(response));
        }

        [Test]
        public void SwitchingSceneOrRenamingInvalidatesTheLoadedView()
        {
            var original = Context("guid-a");
            Assert.IsTrue(original.Matches(Context("guid-a")));
            Assert.IsFalse(original.Matches(Context("guid-b")));
            Assert.IsFalse(original.Matches(Context("guid-a", "Assets/Renamed.unity")));
        }
    }
}
